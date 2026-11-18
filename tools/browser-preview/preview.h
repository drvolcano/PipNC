#ifndef PIPNC_BROWSER_PREVIEW_H
#define PIPNC_BROWSER_PREVIEW_H
/* Worker-only, pure geometry compiler. No trajectory, machine, file or I/O API.
 * Input UTF-8 JSON: {source,compile_context,tools,profile,
 *                   expected_document_key?}.
 * compile_context contains only the exact original optional fields
 * preview_tool_diameter/tool_number/tool_revision. tools/profile must be
 * explicitly supplied (object or null), from the native preview_context.
 * Result UTF-8 JSON: {ok:true,result:<typed native full preview>} or
 * {ok:false,message:{id,params}}. No generated metadata replaces native authority.
 * Typed duration notes use note_codes; drawing_message replaces drawing_note.
 * Analytic geometry and document identity are unchanged.
 * expected_document_key, when supplied, is exactly 64 lowercase hex digits;
 * a mismatch returns an error and no drawing. Maximum input: 8 MiB.
 * Inputs may be released after return. Output belongs to caller, including
 * error replies; release only with pipnc_preview_free. NULL means output OOM.
 * Not reentrant: use one dedicated worker per module instance. */
char *pipnc_preview(const char *input_json);
void pipnc_preview_free(char *output_json);
#endif
