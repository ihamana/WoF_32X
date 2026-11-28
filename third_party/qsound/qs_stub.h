#include <stdint.h>
typedef uint8_t UINT8; typedef int8_t INT8; typedef uint16_t UINT16; typedef int16_t INT16; typedef uint32_t UINT32; typedef int32_t INT32;
#define INLINE static inline
typedef INT32 DEV_SMPL; typedef struct { void *chipInf; } DEV_DATA;
static inline UINT32 pow2_mask(UINT32 v) { UINT32 m = 1; if (!v) return 0; while (m < v) m <<= 1; return m - 1; }
