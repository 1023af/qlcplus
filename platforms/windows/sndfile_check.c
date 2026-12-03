/*
  CI check: open an audio file with the libsndfile that ships with QLC+
  and print what it sees. Exit code 1 if it can't be read.
*/
#include <stdio.h>
#include <sndfile.h>

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: sndfile_check <file>\n");
        return 2;
    }

    printf("%s\n", sf_version_string());

    SF_INFO info = {0};
    SNDFILE *f = sf_open(argv[1], SFM_READ, &info);
    if (f == NULL)
    {
        printf("FAIL open %s: %s\n", argv[1], sf_strerror(NULL));
        return 1;
    }

    short buf[4096];
    sf_count_t total = 0, n;
    while ((n = sf_read_short(f, buf, 4096)) > 0)
        total += n;
    sf_close(f);

    printf("OK %s format=%08x rate=%d ch=%d frames=%lld read=%lld\n",
           argv[1], info.format, info.samplerate, info.channels,
           (long long)info.frames, (long long)total);
    return total > 0 ? 0 : 1;
}
