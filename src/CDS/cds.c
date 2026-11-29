/* CDS 单头文件库的唯一实现单元。
 * confc.h / darray.h / input.h 默认只给声明，必须在一个 .c 里定义实现宏；
 * 与 darray.h 同用时也要在这里同时定义 DARRAY_IMPLEMENTATION，
 * 否则 da_* 没有实现。 */
#define DARRAY_IMPLEMENTATION
#include "darray.h"

#define CONFC_IMPLEMENTATION
#include "confc.h"

#define INPUT_IMPLEMENTATION
#include "input.h"
