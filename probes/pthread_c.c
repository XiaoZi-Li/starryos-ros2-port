#include <pthread.h>
#include <stdio.h>

static void *worker(void *arg) {
    (void)arg;
    puts("starry-probe: pthread-worker-ok");
    return NULL;
}

int main(void) {
    pthread_t thread;
    if (pthread_create(&thread, NULL, worker, NULL) != 0) {
        puts("starry-probe: pthread-create-failed");
        return 1;
    }
    pthread_join(thread, NULL);
    puts("starry-probe: pthread-join-ok");
    return 0;
}
