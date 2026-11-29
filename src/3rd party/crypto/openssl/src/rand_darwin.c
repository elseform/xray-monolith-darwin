/* macOS entropy source for RAND_poll (rand_win.c supplies the Windows one). */
#include <stdlib.h>
#include <openssl/rand.h>

int RAND_poll(void)
{
	unsigned char buf[64];
	arc4random_buf(buf, sizeof(buf));
	RAND_add(buf, sizeof(buf), (double)sizeof(buf));
	return 1;
}
