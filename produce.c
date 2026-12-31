#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <mqueue.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <signal.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#include "consumer.h"

// نتأكدوا إن N و B أعداد صحيحة موجبة.
static int positive_int(const char *s)
{
    char *end;
    errno = 0;
    long value = strtol(s, &end, 10);
    if (errno || s == end || *end != '\0' || value <= 0 || value > INT_MAX)
        return -1;
    return (int)value;
}

// الفرق بين وقتين بالـ milliseconds.
static double elapsed_ms(struct timeval start, struct timeval end)
{
    return (end.tv_sec - start.tv_sec) * 1000.0
         + (end.tv_usec - start.tv_usec) / 1000.0;
}

int main(int argc, char *argv[])
{
    if (argc != 3) {
        fprintf(stderr, "Usage: ./produce N B\n");
        return 1;
    }

    int N = positive_int(argv[1]);
    int B = positive_int(argv[2]);
    if (N < 1 || B < 1) {
        fprintf(stderr, "N and B must be positive integers\n");
        return 1;
    }

    // اسم خاص بكل تشغيل، و Queue تسع B رسائل من نوع int.
    char name[64];
    pid_t parent = getpid();
    snprintf(name, sizeof(name), "/team5_%ld", (long)parent);
    struct mq_attr attr = {0};
    attr.mq_maxmsg = B;
    attr.mq_msgsize = sizeof(int);
    mqd_t mq = mq_open(name, O_CREAT | O_EXCL | O_RDWR, 0600, &attr);
    if (mq == (mqd_t)-1) {
        perror("mq_open");
        return 1;
    }

    // نحذف الاسم بس؛ الـ Queue تبقى موجودة طول ما descriptor مفتوح.
    if (mq_unlink(name) == -1) {
        perror("mq_unlink");
        mq_close(mq);
        return 1;
    }

    // الـ Pipe لنقل t2 من Child للـ Parent فقط، مش الأعداد.
    int timing[2];
    if (pipe(timing) == -1) {
        perror("pipe");
        mq_close(mq);
        return 1;
    }
    // نتعاملوا مع خطأ الـ output لو الـ Terminal تسكر.
    struct sigaction sa = {0};
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGPIPE, &sa, NULL) == -1) {
        perror("sigaction");
        close(timing[0]);
        close(timing[1]);
        mq_close(mq);
        return 1;
    }
    srand((unsigned)time(NULL) ^ (unsigned)parent);

    struct timeval t0, t1, t2;

    // الوقت الأول مباشرة قبل fork().
    if (gettimeofday(&t0, NULL) == -1) {
        perror("gettimeofday");
        close(timing[0]);
        close(timing[1]);
        mq_close(mq);
        return 1;
    }

    pid_t child = fork();
    if (child == -1) {
        perror("fork");
        close(timing[0]);
        close(timing[1]);
        mq_close(mq);
        return 1;
    }

    if (child == 0) {
        close(timing[0]);

        // نستدعوا دالة Consumer متع مودة زي ما هي، من غير تعديل.
        int result = consumer(mq, N);

        // بعد آخر print و mq_close داخل Consumer، نسجلوا t2.
        if (result == 0 && gettimeofday(&t2, NULL) == -1) {
            perror("gettimeofday");
            result = 1;
        }
        if (ferror(stdout))
            result = 1;

        if (result == 0) {
            ssize_t sent;
            do {
                sent = write(timing[1], &t2, sizeof(t2));
            } while (sent == -1 && errno == EINTR);
            if (sent != (ssize_t)sizeof(t2)) {
                fprintf(stderr, "Could not send final timestamp\n");
                result = 1;
            }
        }

        // Consumer نفسها سكرت الـ descriptor، ما نسكروهش مرة ثانية.
        close(timing[1]);

        // لو الاستقبال فشل، نوقف الـ Producer لو كان ما زال Blocked.
        if (result != 0)
            kill(parent, SIGTERM);
        _exit(result);
    }

    close(timing[1]);
    int failed = 0;

    // الوقت الثاني قبل توليد أول رقم.
    if (gettimeofday(&t1, NULL) == -1) {
        perror("gettimeofday");
        failed = 1;
    }

    for (int i = 0; i < N && !failed; i++) {
        int number = rand();
        int sent;

        // نفس Priority لكل الرسائل (FIFO). ما درناش O_NONBLOCK.
        do {
            sent = mq_send(mq, (char *)&number, sizeof(number), 0);
        } while (sent == -1 && errno == EINTR);
        if (sent == -1) {
            perror("mq_send");
            failed = 1;
        }
    }

    if (failed) {
        kill(child, SIGTERM);
    } else {
        // نستقبلوا الزمن النهائي، بعد طباعة آخر رقم في Consumer.
        ssize_t got;
        do {
            got = read(timing[0], &t2, sizeof(t2));
        } while (got == -1 && errno == EINTR);
        if (got != (ssize_t)sizeof(t2)) {
            fprintf(stderr, "Could not read final timestamp\n");
            failed = 1;
        }
    }

    close(timing[0]);
    mq_close(mq);

    // نستناو الـ Child ينتهي، وما نخلوش Zombie Process.
    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (failed || waited != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return 1;

    double init = elapsed_ms(t0, t1);
    double transmission = elapsed_ms(t1, t2);
    if (init < 0 || transmission < 0) {
        fprintf(stderr, "System clock changed during measurement\n");
        return 1;
    }

    printf("Time to initialize system: %.3f ms\n", init);
    printf("Time to transmit data: %.3f ms\n", transmission);
    return fflush(stdout) == EOF || ferror(stdout) ? 1 : 0;
}
