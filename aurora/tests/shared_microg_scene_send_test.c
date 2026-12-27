#include "../shared_microg_worker.c"

struct fixture {
    int fd;
    int invalid_ack;
    int valid;
};

static void *receive_scene(void *user)
{
    struct fixture *f = (struct fixture *)user;
    unsigned char packet[FRAME_HEADER_SIZE + FRAME_CHUNK];
    uint32_t offset = 0;
    uint64_t sequence = 0;
    const uint32_t total = FRAME_CHUNK * 2 + 19;
    while (offset < total) {
        ssize_t size = recv(f->fd, packet, sizeof(packet), MSG_TRUNC);
        if (size <= FRAME_HEADER_SIZE || memcmp(packet, "MGSC", 4) ||
            read32(packet + 4) != 2 || read64(packet + 8) != 7 ||
            read64(packet + 48) != 9 || read64(packet + 56) != 42 || read32(packet + 36) != total ||
            read32(packet + 40) != offset || read32(packet + 44) != (uint32_t)size - FRAME_HEADER_SIZE)
            return NULL;
        if (!offset) sequence = read64(packet + 16);
        if (!sequence || read64(packet + 16) != sequence) return NULL;
        for (ssize_t i = FRAME_HEADER_SIZE; i < size; ++i)
            if (packet[i] != (unsigned char)((offset + i - FRAME_HEADER_SIZE) % 251)) return NULL;
        offset += (uint32_t)size - FRAME_HEADER_SIZE;
    }
    memcpy(packet, "MGSA", 4);
    write64(packet + 4, sequence + (f->invalid_ack ? 1 : 0));
    write32(packet + 12, 1);
    f->valid = send(f->fd, packet, 16, MSG_NOSIGNAL) == 16;
    return NULL;
}

static void *close_during_scene(void *user)
{
    int fd = *(int *)user;
    unsigned char packet[FRAME_HEADER_SIZE + FRAME_CHUNK];
    if (recv(fd, packet, sizeof(packet), 0) > 0) shutdown(fd, SHUT_RDWR);
    return NULL;
}

int main(void)
{
    unsigned char data[FRAME_CHUNK * 2 + 19];
    int sockets[2];
    pthread_t receiver;
    struct fixture f = { -1, 0, 0 };
    for (size_t i = 0; i < sizeof(data); ++i) data[i] = (unsigned char)(i % 251);
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sockets)) return 1;
    frame_fd = sockets[0];
    active_ui_channel = frame_owner_channel = 7;
    ui_generation = frame_owner_generation = 9;
    if (!shared_microg_send_scene(data, sizeof(data), 7, 8, 42)) return 2;
    struct pollfd pending = { sockets[1], POLLIN, 0 };
    if (poll(&pending, 1, 0) != 0) return 3;
    f.fd = sockets[1];
    if (pthread_create(&receiver, NULL, receive_scene, &f)) return 4;
    if (!shared_microg_send_scene(data, sizeof(data), 7, 9, 42)) return 5;
    pthread_join(receiver, NULL);
    if (!f.valid) return 6;
    f.valid = 0;
    f.invalid_ack = 1;
    if (pthread_create(&receiver, NULL, receive_scene, &f)) return 7;
    if (shared_microg_send_scene(data, sizeof(data), 7, 9, 42)) return 8;
    pthread_join(receiver, NULL);
    if (!f.valid) return 9;
    close(sockets[0]);
    close(sockets[1]);
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sockets)) return 10;
    frame_fd = sockets[0];
    if (pthread_create(&receiver, NULL, close_during_scene, &sockets[1])) return 11;
    if (shared_microg_send_scene(data, sizeof(data), 7, 9, 42)) return 12;
    pthread_join(receiver, NULL);
    close(sockets[0]);
    close(sockets[1]);
    return 0;
}
