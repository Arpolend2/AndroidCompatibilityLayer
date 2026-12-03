#include "../codec_mpp.cpp"

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main()
{
    Timing timing;
    CHECK(!timing.addElapsed(std::chrono::milliseconds(10)));
    CHECK(timing.addElapsed(std::chrono::milliseconds(10) + std::chrono::nanoseconds(1)));
    CHECK(timing.addElapsed(std::chrono::milliseconds(20)));
    CHECK(timing.count == 3 && timing.slow == 2 && timing.maximum == 20000);
    timing = Timing{};
    CHECK(timing.count == 0 && timing.slow == 0);
    Mpp api;
    Decoder decoder(api);
    decoder.metricsStart = Clock::now() - std::chrono::seconds(4);
    decoder.putTime.addElapsed(std::chrono::milliseconds(10));
    decoder.putTime.addElapsed(std::chrono::milliseconds(10) + std::chrono::nanoseconds(1));
    decoder.getTime.addElapsed(std::chrono::milliseconds(20));
    decoder.emptyGets = decoder.slowEmptyGets = 1;
    FILE *capture = std::tmpfile();
    CHECK(capture);
    std::fflush(stderr);
    int saved = dup(STDERR_FILENO);
    CHECK(saved >= 0 && dup2(fileno(capture), STDERR_FILENO) >= 0);
    reportPerformance(decoder);
    std::fflush(stderr);
    CHECK(dup2(saved, STDERR_FILENO) >= 0);
    close(saved);
    std::rewind(capture);
    char text[1024] = {};
    CHECK(std::fread(text, 1, sizeof(text) - 1, capture) > 0);
    std::fclose(capture);
    CHECK(std::strstr(text, "put=2 put_us=20000 put_max_us=10000 push_slow=0 pull_slow=0 get_slow=1 empty_slow=1 copy_slow=0 put_slow=1"));
    CHECK(decoder.putTime.count == 0 && decoder.getTime.slow == 0 && decoder.slowEmptyGets == 0);
    std::puts("MPP timing thresholds: OK");
    return 0;
}
