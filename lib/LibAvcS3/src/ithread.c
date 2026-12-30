#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "ih264_typedefs.h"
#include "ithread.h"

typedef struct {
    TaskHandle_t task;
    SemaphoreHandle_t done_sem;
    void *(*fn)(void *);
    void *arg;
} esp_ithread_t;

typedef struct {
    SemaphoreHandle_t sem;
    SemaphoreHandle_t lock;
    volatile int waiters;
} esp_icond_t;

static void esp_ithread_trampoline(void *p) {
    esp_ithread_t *t = (esp_ithread_t *)p;
    if (t && t->fn) t->fn(t->arg);
    if (t && t->done_sem) xSemaphoreGive(t->done_sem);
    vTaskDelete(NULL);
}

UWORD32 ithread_get_handle_size(void) { return sizeof(esp_ithread_t); }
UWORD32 ithread_get_mutex_lock_size(void) { return sizeof(SemaphoreHandle_t); }
WORD32  ithread_get_mutex_struct_size(void) { return sizeof(SemaphoreHandle_t); }
UWORD32 ithread_get_sem_struct_size(void) { return sizeof(SemaphoreHandle_t); }
WORD32  ithread_get_cond_struct_size(void) { return sizeof(esp_icond_t); }
UWORD32 ithread_get_cond_size(void) { return sizeof(esp_icond_t); }

WORD32 ithread_create(void *thread_handle, void *attribute, void *strt, void *argument) {
    (void)attribute;
    esp_ithread_t *t = (esp_ithread_t *)thread_handle;
    if (!t) return -1;
    memset(t, 0, sizeof(*t));
    t->fn = (void *(*)(void *))strt;
    t->arg = argument;
    t->done_sem = xSemaphoreCreateBinary();
    if (!t->done_sem) return -1;
    // Воркер LibAvc запускаем на Core 0 (основной декодер на Core 1 -> реальный параллелизм 2 ядер!)
    BaseType_t rc = xTaskCreatePinnedToCore(esp_ithread_trampoline, "LibAvcW", 6144, t, 1, &t->task, 0);
    if (rc != pdPASS) {
        vSemaphoreDelete(t->done_sem);
        t->done_sem = NULL;
        return -1;
    }
    return 0;
}

void ithread_exit(void *val_ptr) { (void)val_ptr; vTaskDelete(NULL); }

WORD32 ithread_join(void *thread_handle, void **val_ptr) {
    (void)val_ptr;
    esp_ithread_t *t = (esp_ithread_t *)thread_handle;
    if (!t) return -1;
    if (t->done_sem) {
        xSemaphoreTake(t->done_sem, portMAX_DELAY);
        vSemaphoreDelete(t->done_sem);
        t->done_sem = NULL;
    }
    t->task = NULL;
    return 0;
}

WORD32 ithread_mutex_init(void *mutex) {
    SemaphoreHandle_t *m = (SemaphoreHandle_t *)mutex;
    *m = xSemaphoreCreateMutex();
    return (*m != NULL) ? 0 : -1;
}
WORD32 ithread_mutex_destroy(void *mutex) {
    SemaphoreHandle_t *m = (SemaphoreHandle_t *)mutex;
    if (*m) { vSemaphoreDelete(*m); *m = NULL; }
    return 0;
}
WORD32 ithread_mutex_lock(void *mutex) {
    SemaphoreHandle_t *m = (SemaphoreHandle_t *)mutex;
    if (*m) xSemaphoreTake(*m, portMAX_DELAY);
    return 0;
}
WORD32 ithread_mutex_unlock(void *mutex) {
    SemaphoreHandle_t *m = (SemaphoreHandle_t *)mutex;
    if (*m) xSemaphoreGive(*m);
    return 0;
}

void ithread_yield(void) { taskYIELD(); }
void ithread_sleep(UWORD32 u4_time) { vTaskDelay(pdMS_TO_TICKS(u4_time * 1000U)); }
void ithread_msleep(UWORD32 u4_time_ms) { vTaskDelay(pdMS_TO_TICKS(u4_time_ms)); }
void ithread_usleep(UWORD32 u4_time_us) {
    UWORD32 ms = u4_time_us / 1000U;
    if (ms > 0) vTaskDelay(pdMS_TO_TICKS(ms));
    else taskYIELD();
}

WORD32 ithread_sem_init(void *sem, WORD32 pshared, UWORD32 value) {
    (void)pshared;
    SemaphoreHandle_t *s = (SemaphoreHandle_t *)sem;
    *s = xSemaphoreCreateCounting(64, value);
    return (*s != NULL) ? 0 : -1;
}
WORD32 ithread_sem_post(void *sem) {
    SemaphoreHandle_t *s = (SemaphoreHandle_t *)sem;
    if (*s) xSemaphoreGive(*s);
    return 0;
}
WORD32 ithread_sem_wait(void *sem) {
    SemaphoreHandle_t *s = (SemaphoreHandle_t *)sem;
    if (*s) xSemaphoreTake(*s, portMAX_DELAY);
    return 0;
}
WORD32 ithread_sem_destroy(void *sem) {
    SemaphoreHandle_t *s = (SemaphoreHandle_t *)sem;
    if (*s) { vSemaphoreDelete(*s); *s = NULL; }
    return 0;
}

WORD32 ithread_set_affinity(WORD32 core_id) { (void)core_id; return 0; }
void ithread_set_name(CHAR *pc_thread_name) { (void)pc_thread_name; }

WORD32 ithread_cond_init(void *cond) {
    esp_icond_t *c = (esp_icond_t *)cond;
    c->sem = xSemaphoreCreateCounting(16, 0);
    c->lock = xSemaphoreCreateMutex();
    c->waiters = 0;
    return (c->sem && c->lock) ? 0 : -1;
}
WORD32 ithread_cond_destroy(void *cond) {
    esp_icond_t *c = (esp_icond_t *)cond;
    if (c->sem) { vSemaphoreDelete(c->sem); c->sem = NULL; }
    if (c->lock) { vSemaphoreDelete(c->lock); c->lock = NULL; }
    c->waiters = 0;
    return 0;
}
WORD32 ithread_cond_wait(void *cond, void *mutex) {
    esp_icond_t *c = (esp_icond_t *)cond;
    if (!c || !c->sem || !c->lock) return -1;
    xSemaphoreTake(c->lock, portMAX_DELAY);
    c->waiters++;
    xSemaphoreGive(c->lock);
    ithread_mutex_unlock(mutex);
    xSemaphoreTake(c->sem, portMAX_DELAY);
    ithread_mutex_lock(mutex);
    return 0;
}
WORD32 ithread_cond_signal(void *cond) {
    esp_icond_t *c = (esp_icond_t *)cond;
    if (!c || !c->sem || !c->lock) return -1;
    xSemaphoreTake(c->lock, portMAX_DELAY);
    if (c->waiters > 0) {
        c->waiters--;
        xSemaphoreGive(c->sem);
    }
    xSemaphoreGive(c->lock);
    return 0;
}
WORD32 ithread_cond_broadcast(void *cond) {
    esp_icond_t *c = (esp_icond_t *)cond;
    if (!c || !c->sem || !c->lock) return -1;
    xSemaphoreTake(c->lock, portMAX_DELAY);
    while (c->waiters > 0) {
        c->waiters--;
        xSemaphoreGive(c->sem);
    }
    xSemaphoreGive(c->lock);
    return 0;
}
