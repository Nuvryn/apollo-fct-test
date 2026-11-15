#include <stdatomic.h>
typedef atomic_int atomic_t;
static inline int atomic_get(atomic_t *value) { return atomic_load(value); }
static inline void atomic_set(atomic_t *value, int next) { atomic_store(value, next); }
static inline int atomic_cas(atomic_t *value, int before, int after) { return atomic_compare_exchange_strong(value, &before, after); }
