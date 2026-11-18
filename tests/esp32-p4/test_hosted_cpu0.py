"""Offline tests of the actual Hosted CPU0 adapter and original SDK cancel ABI.

No SDK/vendor source is changed. Task/allocator boundaries are mocked; the
production adapter is compiled together with the pinned public OS-table header
and the verbatim original hosted_thread_cancel function.
"""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
HOSTED = ROOT / "src/firmware/managed_components/espressif__esp_hosted"
ADAPTER = ROOT / "src/firmware/main/p4_hosted_cpu0.c"
GUARD = ROOT / "tools/esp32-p4/hosted_cpu0_guard.cmake"
SANITIZE = "--sanitize" in sys.argv
if SANITIZE:
    sys.argv.remove("--sanitize")

SDKCONFIG = """#pragma once
#ifndef CONFIG_IDF_TARGET_ESP32P4
#define CONFIG_IDF_TARGET_ESP32P4 1
#endif
#ifndef CONFIG_ESP_HOSTED_USE_MEMPOOL
#define CONFIG_ESP_HOSTED_USE_MEMPOOL 1
#endif
#ifndef CONFIG_ESP_HOSTED_DFLT_TASK_FROM_SPIRAM
#define CONFIG_ESP_HOSTED_DFLT_TASK_FROM_SPIRAM 0
#endif
#ifndef CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0
#define CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0 1
#endif
#ifndef CONFIG_LWIP_TCPIP_TASK_AFFINITY
#define CONFIG_LWIP_TCPIP_TASK_AFFINITY 0
#endif
"""
FREERTOS = """#pragma once
#include <stdint.h>
#include <stddef.h>
#ifndef configNUM_CORES
#define configNUM_CORES 2
#endif
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef struct MockTask *TaskHandle_t;
typedef void (*TaskFunction_t)(void*);
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define pdPASS 1
#define pdFAIL 0
void mock_enter(portMUX_TYPE*);
void mock_exit(portMUX_TYPE*);
void mock_assert(int);
#define portENTER_CRITICAL(m) mock_enter(m)
#define portEXIT_CRITICAL(m) mock_exit(m)
#define configASSERT(x) mock_assert(!!(x))
int xPortGetCoreID(void);
"""
TASK = """#pragma once
#include "FreeRTOS.h"
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t,const char*,uint32_t,void*,UBaseType_t,TaskHandle_t*,BaseType_t);
BaseType_t xTaskGetCoreID(TaskHandle_t);
void vTaskDelete(TaskHandle_t);
"""
FIXTURE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include "freertos/task.h"
#define H_USE_MEMPOOL 1
#include "esp_hosted_os_abstraction.h"
#include "p4_hosted_cpu0.h"
static unsigned checks,allocations,frees,live,entry_calls,task_count,create_calls,deleted;
static unsigned lock_depth;static bool alloc_fail,create_fail,immediate,expect_assert;static jmp_buf assertion;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"line %d: %s\\n",__LINE__,#x);abort();}}while(0)
struct MockTask{TaskFunction_t fn;void *argument;unsigned priority,stack;int affinity,core;bool alive;char name[64];};
static struct MockTask tasks[64];static TaskHandle_t current;
static void *last_alloc,*last_free;
static void *original_create(const char *n,uint32_t p,uint32_t s,void (*f)(void const *),void *a){(void)n;(void)p;(void)s;(void)f;(void)a;abort();}
static void *host_malloc(size_t n){allocations++;if(alloc_fail)return NULL;void *p=malloc(n);CHECK(p);live++;last_alloc=p;return p;}
static void host_free(void *p){CHECK(p!=NULL);CHECK(live>0);last_free=p;live--;frees++;free(p);}
hosted_osi_funcs_t g_hosted_osi_funcs={._h_malloc=host_malloc,._h_free=host_free,._h_thread_create=original_create};
struct hosted_config_t g_h={.funcs=&g_hosted_osi_funcs};
static bool normal_constructor_saw_hook;
static void __attribute__((constructor)) sdk_default_constructor(void){normal_constructor_saw_hook=g_hosted_osi_funcs._h_thread_create!=original_create;}
void mock_enter(portMUX_TYPE *m){(void)m;CHECK(lock_depth==0);lock_depth++;}
void mock_exit(portMUX_TYPE *m){(void)m;CHECK(lock_depth==1);lock_depth--;}
void mock_assert(int condition){if(!condition){CHECK(expect_assert);longjmp(assertion,1);}}
int xPortGetCoreID(void){CHECK(current!=NULL);return current->core;}
BaseType_t xTaskGetCoreID(TaskHandle_t task){if(!task)task=current;CHECK(task!=NULL);return task->affinity;}
static bool run_task(TaskHandle_t task){if(!task->alive)return false;current=task;task->fn(task->argument);current=NULL;return true;}
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn,const char *name,uint32_t stack,void *arg,UBaseType_t priority,TaskHandle_t *out,BaseType_t core){
 CHECK(lock_depth==0);create_calls++;if(create_fail){*out=NULL;return pdFAIL;}
 CHECK(task_count<64);TaskHandle_t task=&tasks[task_count++];*task=(struct MockTask){.fn=fn,.argument=arg,.priority=priority,.stack=stack,.affinity=core,.core=core,.alive=true};
 if(name)snprintf(task->name,sizeof(task->name),"%s",name);*out=task;if(immediate)run_task(task);return pdPASS;
}
void vTaskDelete(TaskHandle_t task){CHECK(lock_depth==0);if(!task)task=current;CHECK(task!=NULL);CHECK(task->alive);task->alive=false;deleted++;}
#define ESP_LOGE(...) ((void)0)
#define RET_INVALID (-1)
#define RET_OK 0
typedef TaskHandle_t thread_handle_t;
#define HOSTED_FREE(p) do{g_h.funcs->_h_free(p);p=NULL;}while(0)
SDK_CANCEL
#include "p4_hosted_cpu0.c"
static void entry(void const *argument){CHECK(argument==(void*)0x1234);entry_calls++;}
static void *create(const char *name,unsigned priority,unsigned stack){return g_hosted_osi_funcs._h_thread_create(name,priority,stack,entry,(void*)0x1234);}
static P4HostedCpu0Snapshot snapshot(void){P4HostedCpu0Snapshot s;p4_hosted_cpu0_snapshot(&s);return s;}
int main(int argc,char **argv){
 /* Mach-O does not implement the IDF RISC-V constructor ordering. Execute
  * its two real callbacks in IDF's documented priority/default order here;
  * the separate source/section contract test checks that target ordering. */
 install_hosted_cpu0();sdk_default_constructor();
 CHECK(argc==2);CHECK(normal_constructor_saw_hook);CHECK(snapshot().installed);CHECK(allocations==0);CHECK(create_calls==0);p4_hosted_cpu0_snapshot(NULL);
 const char *test=argv[1];
 if(!strcmp(test,"constructor")){CHECK(g_hosted_osi_funcs._h_thread_create!=original_create);CHECK(snapshot().record_count==0);}
 else if(!strcmp(test,"invalid-entry")){CHECK(g_hosted_osi_funcs._h_thread_create("bad",23,3072,NULL,NULL)==NULL);CHECK(allocations==0);CHECK(snapshot().create_failures==1);}
 else if(!strcmp(test,"allocation-failure")){alloc_fail=true;CHECK(create("sdio_read",23,3072)==NULL);CHECK(create_calls==0);CHECK(snapshot().create_failures==1);}
 else if(!strcmp(test,"create-failure")){create_fail=true;CHECK(create("rpc_tx",23,5120)==NULL);CHECK(allocations==1);CHECK(frees==1);CHECK(last_free==last_alloc);CHECK(snapshot().created==0);CHECK(snapshot().started==0);}
 else if(!strcmp(test,"cancel-before-entry")){void *h=create("sdio_read",23,3072);CHECK(h==last_alloc);CHECK(task_count==1);CHECK(*(TaskHandle_t*)h==&tasks[0]);CHECK(snapshot().created==1);CHECK(snapshot().started==0);CHECK(hosted_thread_cancel(h)==RET_OK);CHECK(last_free==h);CHECK(deleted==1);CHECK(!run_task(&tasks[0]));CHECK(entry_calls==0);CHECK(snapshot().started==0);}
 else if(!strcmp(test,"entry")||!strcmp(test,"entry-before-return")){immediate=!strcmp(test,"entry-before-return");void *h=create("sdio_process_rx",23,6784);CHECK(h);CHECK(tasks[0].priority==23);CHECK(tasks[0].stack==6784);CHECK(tasks[0].affinity==0);CHECK(!strcmp(tasks[0].name,"sdio_process_rx"));if(!immediate)CHECK(run_task(&tasks[0]));CHECK(entry_calls==1);P4HostedCpu0Snapshot s=snapshot();CHECK(s.created==1&&s.started==1&&s.affinity_failures==0);CHECK(s.record_count==1);CHECK(!strcmp(s.tasks[0].name,"sdio_process_rx"));CHECK(s.tasks[0].priority==23&&s.tasks[0].stack_bytes==6784);CHECK(s.tasks[0].affinity_core==0&&s.tasks[0].observed_core==0);CHECK(s.tasks[0].created&&s.tasks[0].started);CHECK(hosted_thread_cancel(h)==0);CHECK(last_free==h);}
 else if(!strcmp(test,"wrong-core")||!strcmp(test,"wrong-affinity")){void *h=create("rpc_rx",23,5120);CHECK(h);if(!strcmp(test,"wrong-core"))tasks[0].core=1;else tasks[0].affinity=-1;expect_assert=true;if(!setjmp(assertion))run_task(&tasks[0]);current=NULL;CHECK(entry_calls==0);CHECK(snapshot().affinity_failures==1);CHECK(snapshot().started==1);CHECK(hosted_thread_cancel(h)==0);}
 else if(!strcmp(test,"bounded-records")){void *handles[24];for(unsigned i=0;i<24;i++){handles[i]=create(i==0?"a-name-longer-than-sixteen-bytes":NULL,i+1,1024+i);CHECK(handles[i]);CHECK(run_task(&tasks[i]));}P4HostedCpu0Snapshot s=snapshot();CHECK(s.created==24&&s.started==24&&s.affinity_failures==0);CHECK(s.record_count==16&&s.records_dropped==8);CHECK(strlen(s.tasks[0].name)==15);CHECK(s.tasks[1].name[0]==0);for(unsigned i=0;i<24;i++){CHECK(tasks[i].priority==i+1);CHECK(tasks[i].stack==1024+i);CHECK(hosted_thread_cancel(handles[i])==0);}CHECK(entry_calls==24);}
 else if(!strcmp(test,"foreign-table")){hosted_osi_funcs_t other=g_hosted_osi_funcs;g_h.funcs=&other;CHECK(create("rpc_rx",23,5120)==NULL);CHECK(create_calls==0);CHECK(allocations==0);CHECK(snapshot().create_failures==1);}
 else if(!strcmp(test,"cancel-null")){CHECK(hosted_thread_cancel(NULL)==RET_INVALID);CHECK(deleted==0);CHECK(frees==0);}
 else CHECK(false);
 CHECK(live==0);CHECK(lock_depth==0);printf("%s: %u checks PASS\\n",test,checks);return 0;
}
'''

class HostedCpu0Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix="pipnc-hosted-cpu0-")
        cls.path = Path(cls.tmp.name)
        (cls.path / "freertos").mkdir()
        (cls.path / "sdkconfig.h").write_text(SDKCONFIG)
        (cls.path / "freertos/FreeRTOS.h").write_text(FREERTOS)
        (cls.path / "freertos/task.h").write_text(TASK)
        (cls.path / "esp_event_base.h").write_text("#pragma once\ntypedef const char *esp_event_base_t;\n")
        (cls.path / "esp_idf_version.h").write_text("#pragma once\n#define ESP_IDF_VERSION_VAL(a,b,c) (((a)<<16)|((b)<<8)|(c))\n#ifndef ESP_IDF_VERSION\n#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(5,5,4)\n#endif\n")
        original = (HOSTED / "host/port/esp/freertos/src/port_esp_hosted_host_os.c").read_text()
        start = original.index("int hosted_thread_cancel(")
        end = original.index("\n}", start) + 2
        cls.fixture = cls.path / "fixture.c"
        cls.fixture.write_text(FIXTURE.replace("SDK_CANCEL", original[start:end]))
        cls.flags = [os.environ.get("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-DP4_HOSTED_CPU0_ABI_VERIFIED=21211", "-I"+str(cls.path), "-I"+str(HOSTED/"host"), "-I"+str(ADAPTER.parent)]
        if SANITIZE:
            cls.flags += ["-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        cls.binary = cls.path / "test-hosted-cpu0"
        subprocess.run(cls.flags + [str(cls.fixture), "-o", str(cls.binary)], check=True, capture_output=True, text=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def scenario(self, name):
        run = subprocess.run([str(self.binary), name], capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout+run.stderr)
        self.assertIn("checks PASS", run.stdout)

    def test_constructor_precedes_hosted_default_init(self): self.scenario("constructor")
    def test_invalid_entry_never_allocates_or_creates(self): self.scenario("invalid-entry")
    def test_allocator_failure(self): self.scenario("allocation-failure")
    def test_create_failure_frees_single_original_cancel_wrapper(self): self.scenario("create-failure")
    def test_original_cancel_before_entry_has_no_second_context_or_leak(self): self.scenario("cancel-before-entry")
    def test_entry_proves_cpu0_and_keeps_stack_priority_argument(self): self.scenario("entry")
    def test_high_priority_entry_before_creator_returns(self): self.scenario("entry-before-return")
    def test_unexpected_actual_core_never_calls_hosted_entry(self): self.scenario("wrong-core")
    def test_unexpected_affinity_never_calls_hosted_entry(self): self.scenario("wrong-affinity")
    def test_bounded_records_and_cancel_after_entry(self): self.scenario("bounded-records")
    def test_foreign_os_table_is_not_silently_used(self): self.scenario("foreign-table")
    def test_original_cancel_null_abi(self): self.scenario("cancel-null")

    def test_pinned_idf_runs_priority_constructors_before_default_hosted_constructor(self):
        source = ADAPTER.read_text()
        startup = (ROOT/".local/esp-idf/components/esp_system/startup.c").read_text()
        linker = (ROOT/".local/esp-idf/components/esp_system/ld/esp32p4/sections.ld.in").read_text()
        hosted = (HOSTED/"host/port/esp/freertos/src/port_esp_hosted_host_init.c").read_text()
        self.assertIn("constructor(101)", source)
        self.assertIn("__attribute__((constructor)) esp_hosted_host_init", hosted)
        self.assertLess(startup.index("for (p = &__init_priority_array_start;"), startup.index("for (p = &__init_array_end - 1;"))
        self.assertIn(".init_array.*", linker)
        self.assertLess(linker.index("__init_priority_array_start"), linker.index("__init_array_start"))

    def test_compile_time_contract_rejects_unreviewed_variants(self):
        cases = {
            "P4_HOSTED_CPU0_ABI_VERIFIED=21210": "version/hash guard",
            "CONFIG_IDF_TARGET_ESP32P4=0": "only for ESP32-P4",
            "ESP_IDF_VERSION=0": "changing ESP-IDF",
            "CONFIG_ESP_HOSTED_USE_MEMPOOL=0": "mempool members",
            "CONFIG_ESP_HOSTED_DFLT_TASK_FROM_SPIRAM=1": "StaticPinned",
            "CONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE=1": "preserve CORE and EtherCAT",
            "configNUM_CORES=1": "dual-core",
            "H_USE_MEMPOOL=0": "OS table configuration",
            "CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0=0": "explicitly on CPU0",
            "CONFIG_LWIP_TCPIP_TASK_AFFINITY=2147483647": "explicitly on CPU0",
        }
        for macro, reason in cases.items():
            with self.subTest(macro=macro):
                flags = [x for x in self.flags if not x.startswith("-DP4_HOSTED_CPU0_ABI_VERIFIED")]
                if not macro.startswith("P4_HOSTED_CPU0_ABI_VERIFIED"):
                    flags += ["-DP4_HOSTED_CPU0_ABI_VERIFIED=21211"]
                result = subprocess.run(flags + ["-D"+macro, "-fsyntax-only", str(ADAPTER)], capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(reason, result.stderr)
        flags = [x for x in self.flags if not x.startswith("-DP4_HOSTED_CPU0_ABI_VERIFIED")]
        result = subprocess.run(flags + ["-fsyntax-only", str(ADAPTER)], capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("version/hash guard", result.stderr)

    def test_exact_vendor_sources_pass_and_each_changed_source_version_or_missing_file_fails(self):
        cmake = shutil.which("cmake")
        if not cmake:
            candidates = ROOT/".local/tools/tools/cmake"
            cmake = next((str(path) for path in candidates.glob("*/CMake.app/Contents/bin/cmake") if path.is_file()), None)
            if not cmake:
                cmake = next((str(path) for path in candidates.glob("*/bin/cmake") if path.is_file()), None)
            if not cmake:
                cmake = next((str(path) for path in (ROOT/".local/tools/python_env").glob("*/bin/cmake") if path.is_file()), None)
        self.assertIsNotNone(cmake)
        component = self.path / "component with spaces"
        files = ["idf_component.yml", "host/esp_hosted_os_abstraction.h", "host/port/esp/freertos/src/port_esp_hosted_host_os.c", "host/port/esp/freertos/src/port_esp_hosted_host_init.c"]
        for name in files:
            target = component/name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(HOSTED/name, target)
        script = self.path/"guard.cmake"
        script.write_text(f'include("{GUARD.as_posix()}")\np4_hosted_cpu0_guard("{component.as_posix()}")\n')
        def run(): return subprocess.run([cmake, "-P", str(script)], capture_output=True, text=True)
        self.assertEqual(run().returncode, 0)
        for name in files:
            with self.subTest(file=name):
                target = component/name
                before = target.read_bytes()
                target.write_bytes(before.replace(b"version: 2.12.11", b"version: 2.12.12") if name==files[0] else before+b"\n/* ABI changed */\n")
                self.assertNotEqual(run().returncode, 0)
                target.write_bytes(before)
                target.unlink()
                self.assertNotEqual(run().returncode, 0)
                target.write_bytes(before)
                self.assertEqual(run().returncode, 0)

if __name__ == "__main__":
    unittest.main()
