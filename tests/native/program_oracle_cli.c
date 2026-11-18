/* Development-only stdin/stdout adapter for the pure native compiler. */
#define _POSIX_C_SOURCE 200809L
#include "../../src/backend/programs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    char *line = NULL;
    size_t capacity = 0;
    while (getline(&line, &capacity, stdin) > 0) {
        cJSON *query = cJSON_Parse(line), *result = NULL;
        const cJSON *action = cJSON_GetObjectItem(query, "action");
        char error[1024] = {0};
        if (cJSON_IsString(action) && !strcmp(action->valuestring, "sample")) {
            const cJSON *block = cJSON_GetObjectItem(query, "block");
            const cJSON *profile = cJSON_GetObjectItem(query, "profile");
            double xyz[3] = {0, 0, 0};
            const cJSON *position = cJSON_GetObjectItem(query, "position");
            for (int i = 0; i < 3; i++) {
                const cJSON *v = cJSON_GetArrayItem(position, i);
                if (cJSON_IsNumber(v))
                    xyz[i] = v->valuedouble;
            }
            native_segment_position(block, profile,
                                    cJSON_GetNumberValue(cJSON_GetObjectItem(query, "elapsed")), xyz);
            result = cJSON_CreateObject();
            cJSON_AddNumberToObject(result, "duration", native_segment_duration(block, profile));
            cJSON *coordinates = cJSON_AddArrayToObject(result, "position");
            for (int i = 0; i < 3; i++)
                cJSON_AddItemToArray(coordinates, cJSON_CreateNumber(xyz[i]));
        } else {
            result = native_program_request(cJSON_IsString(action) ? action->valuestring : "program_compile",
                                            cJSON_GetObjectItem(query, "data"),
                                            cJSON_GetObjectItem(query, "tools"),
                                            cJSON_GetObjectItem(query, "profile"), error, sizeof(error));
        }
        cJSON *reply = cJSON_CreateObject();
        cJSON_AddBoolToObject(reply, "ok", result != NULL);
        if (result)
            cJSON_AddItemToObject(reply, "result", result);
        else
            cJSON_AddStringToObject(reply, "error", error);
        char *serialized = cJSON_PrintUnformatted(reply);
        puts(serialized ? serialized : "{}");
        fflush(stdout);
        free(serialized);
        cJSON_Delete(reply);
        cJSON_Delete(query);
    }
    free(line);
    return 0;
}
