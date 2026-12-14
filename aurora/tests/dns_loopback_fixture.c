#include <arpa/inet.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int main(void)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in local = { .sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    assert(fd >= 0);
    assert(bind(fd, (const struct sockaddr *)&local, sizeof(local)) == 0);
    puts("DNS_FIXTURE_READY");
    fflush(stdout);
    alarm(180);
    for (;;) {
        struct sockaddr_in from;
        socklen_t from_size = sizeof(from);
        uint8_t message[512];
        ssize_t length = recvfrom(fd, message, sizeof(message) - 16, 0, (struct sockaddr *)&from, &from_size);
        size_t end = 12;
        int type, missing;
        if (length < 17 || message[4] != 0 || message[5] != 1) continue;
        while (end < (size_t)length && message[end] && message[end] <= 63) end += message[end] + 1;
        if (end + 5 > (size_t)length || message[end] != 0) continue;
        missing = message[12] == 7 && !memcmp(message + 13, "missing", 7);
        type = message[end + 2];
        end += 5;
        message[2] = 0x81;
        message[3] = missing ? 0x83 : 0x80;
        memset(message + 6, 0, 6);
        if (!missing && (type == 1 || type == 16)) {
            static const uint8_t fields[] = {0xc0, 0x0c, 0, 0, 0, 1, 0, 0, 0, 42, 0, 0};
            message[7] = 1;
            memcpy(message + end, fields, sizeof(fields));
            message[end + 3] = (uint8_t)type;
            message[end + 11] = type == 1 ? 4 : 3;
            end += sizeof(fields);
            if (type == 1) {
                memcpy(message + end, "\xc0\x00\x02\x07", 4);
                end += 4;
            } else {
                memcpy(message + end, "\x02tx", 3);
                end += 3;
            }
        }
        if (sendto(fd, message, end, 0, (const struct sockaddr *)&from, from_size) != (ssize_t)end) return 1;
    }
}
