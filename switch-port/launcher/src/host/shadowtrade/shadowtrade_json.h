/* A small JSON tree for Shadowtrade's journal and its server's answers (shadowtrade_client.c): the PC launcher keeps its
 * journal as JSON objects (src/shadowtrade.js), and this keeps the same shape, so the C code can follow that code
 * line by line. A key that isn't there is JavaScript's `undefined`: it isn't written. Strings are UTF-8. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct Json Json;
struct Json {
    JType type;
    double num;                 /* J_NUM; J_BOOL: 0 or 1 */
    char* str;                  /* J_STR; J_ARR/J_OBJ: unused */
    Json** v; char** k; int n, cap;   /* J_ARR: v; J_OBJ: v and k, in the order the keys were added */
};

Json* j_null(void);
Json* j_bool(int b);
Json* j_num(double d);
Json* j_str(const char* s);                     /* copies */
Json* j_arr(void);
Json* j_obj(void);
void j_free(Json* j);
Json* j_clone(const Json* j);

/* objects: j_set takes the value (a key set again keeps its place); NULL value removes the key (undefined) */
void j_set(Json* o, const char* key, Json* value);
Json* j_get(const Json* o, const char* key);    /* NULL: not there */
void j_push(Json* a, Json* value);              /* takes it */
void j_unshift(Json* a, Json* value);
void j_truncate(Json* a, int n);                /* keeps the first n */

/* typed reads, with a fallback when the key is missing or another type */
const char* j_text(const Json* o, const char* key, const char* fallback);
double j_number(const Json* o, const char* key, double fallback);
int j_truthy(const Json* o, const char* key);   /* JavaScript's Boolean(o[key]) */

/* parse: a tree, or NULL when the text isn't JSON (why optional) */
Json* j_parse(const char* text, char* why, size_t why_n);
/* write: malloc'd. indent 0: compact in insertion order (a request body), 2: JSON.stringify(x, null, 2) with the keys sorted
 * (the journal file: the PC's order of keys depends on its history, so both are compared in this one) */
char* j_dump(const Json* j, int indent);

/* base64 as Node's Buffer does it (standard alphabet, padded); decode ignores what isn't base64 */
char* b64_encode(const uint8_t* data, size_t n);        /* malloc'd text */
uint8_t* b64_decode(const char* text, size_t* n);       /* malloc'd (never NULL) */
