#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define BUFFER_SIZE 4096

static int write_all(int fd, const char *buffer, size_t count)
{
    size_t total = 0;

    while (total < count) {
        ssize_t written = write(fd, buffer + total, count - total);

        if (written == -1) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }

        total += (size_t)written;
    }

    return 0;
}

int main(int argc, char *argv[])
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <source> <destination>\n", argv[0]);
        return EXIT_FAILURE;
    }

    int source = open(argv[1], O_RDONLY);

    if (source == -1) {
        perror("open source");
        return EXIT_FAILURE;
    }

    int destination = open(argv[2], O_WRONLY | O_CREAT, 0644);

    if (destination == -1) {
        perror("open destination");
        close(source);
        return EXIT_FAILURE;
    }

    struct stat in, out;

    if (fstat(source, &in) == -1 || fstat(destination, &out) == -1) {
        perror("fstat");
        close(source);
        close(destination);
        return EXIT_FAILURE;
    }

    if (in.st_dev == out.st_dev && in.st_ino == out.st_ino) {
        fprintf(stderr, "source and destination are the same file\n");
        close(source);
        close(destination);
        return EXIT_FAILURE;
    }

    int status = EXIT_SUCCESS;

    if (S_ISREG(out.st_mode) && ftruncate(destination, 0) == -1) {
        perror("ftruncate");
        status = EXIT_FAILURE;
    }

    char buffer[BUFFER_SIZE];

    while (status == EXIT_SUCCESS) {
        ssize_t bytes_read = read(source, buffer, sizeof(buffer));

        if (bytes_read == 0) {
            break;
        }

        if (bytes_read == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("read");
            status = EXIT_FAILURE;
        } else if (write_all(destination, buffer, (size_t)bytes_read) == -1) {
            perror("write");
            status = EXIT_FAILURE;
        }
    }

    if (close(source) == -1) {
        perror("close source");
        status = EXIT_FAILURE;
    }

    if (close(destination) == -1) {
        perror("close destination");
        status = EXIT_FAILURE;
    }

    return status;
}


