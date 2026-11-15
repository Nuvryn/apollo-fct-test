#ifndef ETH_TEST_KERNEL_H
#define ETH_TEST_KERNEL_H
#include <pthread.h>
#include <stdint.h>
struct k_mutex { pthread_mutex_t native; };
struct k_sem { pthread_mutex_t lock; pthread_cond_t changed; unsigned int count; };
#define K_MUTEX_DEFINE(name) struct k_mutex name = {PTHREAD_MUTEX_INITIALIZER}
#define K_SEM_DEFINE(name, initial, limit) struct k_sem name = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, initial}
#define K_FOREVER -1
#define K_MSEC(ms) (ms)
#define K_THREAD_DEFINE(...)
int k_mutex_lock(struct k_mutex *mutex, int timeout);
int k_mutex_unlock(struct k_mutex *mutex);
void k_sem_reset(struct k_sem *sem);
void k_sem_give(struct k_sem *sem);
int k_sem_take(struct k_sem *sem, int timeout);
int64_t k_uptime_get(void);
void k_sleep(int ms);
#endif
