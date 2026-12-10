#include "lib01.h"

int main(int argc, char **argv)
{
	const char *msg = "Hello from a custom Linux 0.01 binary!\n";

	write(1, msg, strlen(msg));
	if (argc > 1) {
		write(1, "argv[1] = ", 10);
		write(1, argv[1], strlen(argv[1]));
		write(1, "\n", 1);
	}
	return 0;
}
