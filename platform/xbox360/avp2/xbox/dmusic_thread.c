/* avp360: the only C11 thread calls dmusic makes (mtx_init/destroy/lock/unlock), on the xsdk's pthreads. Takes the
 * place of dmusic's src/thread/Thread.Posix.c, which also brings TSS, timed waits and sched_yield. */
#include "thread/Thread.h"

int mtx_init(mtx_t *mtx, int type)
{
	pthread_mutexattr_t attr;
	pthread_mutexattr_init(&attr);
	if (type & mtx_recursive)
		pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
	int r = pthread_mutex_init(mtx, &attr);
	pthread_mutexattr_destroy(&attr);
	return r == 0 ? thrd_success : thrd_error;
}

void mtx_destroy(mtx_t *mtx) { pthread_mutex_destroy(mtx); }
int mtx_lock(mtx_t *mtx) { return pthread_mutex_lock(mtx) == 0 ? thrd_success : thrd_error; }
int mtx_trylock(mtx_t *mtx) { return pthread_mutex_trylock(mtx) == 0 ? thrd_success : thrd_busy; }
int mtx_unlock(mtx_t *mtx) { return pthread_mutex_unlock(mtx) == 0 ? thrd_success : thrd_error; }
