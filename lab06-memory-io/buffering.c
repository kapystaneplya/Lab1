#include <stdio.h>
#include <unistd.h>

int main(void)
{
    printf("A");
    printf("B");
    printf("C");

    fflush(stdout);

    if (write(STDOUT_FILENO, "D", 1) == -1) {
        perror("write");
        return 1;
    }

    return 0;
}