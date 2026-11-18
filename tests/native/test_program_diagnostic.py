#!/usr/bin/env python3
"""Offline: actual NC compiler typed predicates and every allocation boundary."""
from pathlib import Path
import subprocess
import tempfile
import sys
root=Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix='pipnc-nc-diagnostic-') as out:
    flags=['-std=c11','-O2','-Wall','-Wextra','-Werror']
    if '--sanitize' in sys.argv:
        flags+=['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer']
    json=root/'.local/esp-idf/components/json/cJSON'
    ssl=Path('/opt/homebrew/opt/openssl@3')
    if not ssl.is_dir():
        ssl=Path(subprocess.check_output(['pkg-config','--variable=prefix','openssl'],text=True).strip())
    inc=['-I'+str(ssl/'include'),'-I'+str(root/'src/firmware/main/compat'),'-I'+str(json)]
    obj=str(Path(out)/'json.o');binary=str(Path(out)/'test')
    subprocess.run(['cc',*flags,*inc,'-Wno-deprecated-declarations','-c',str(json/'cJSON.c'),'-o',obj],check=True)
    subprocess.run(['cc',*flags,*inc,str(root/'tests/native/test_program_diagnostic.c'),obj,'-L'+str(ssl/'lib'),'-lcrypto','-lm','-o',binary],check=True)
    subprocess.run([binary],check=True,cwd=root)
