/* lowprio.h: drop the calling thread's CPU and I/O priority. */
#ifndef QTAG_LOWPRIO_H
#define QTAG_LOWPRIO_H

/* Calling thread gets nice 19; I/O class idle if idle_io, else best-effort lowest level. */
void lowprio_thread(int idle_io);

#endif
