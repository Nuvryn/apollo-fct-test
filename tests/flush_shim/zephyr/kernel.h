#include <stdint.h>
struct k_sem { unsigned int count; };
#define K_SEM_DEFINE(name, initial, limit) struct k_sem name = {initial}
#define K_MSEC(ms) (ms)
void k_sem_reset(struct k_sem *sem);
void k_sem_give(struct k_sem *sem);
int k_sem_take(struct k_sem *sem, int timeout);
