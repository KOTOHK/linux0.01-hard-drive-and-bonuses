/* clear - ANSI clear screen for Linux 0.01. */
#include "lib01.h"

int main(int argc, char **argv)
{
	const char *seq = "\033[H\033[2J";
	(void) argc;
	(void) argv;
	write(1, seq, strlen(seq));
	return 0;
}
