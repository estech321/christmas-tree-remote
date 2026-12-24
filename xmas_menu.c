/*
 * xmas_menu.c - menu-driven Christmas tree remote on GPIO4 (physical pin 7).
 * For Raspberry Pi 0-4 (not Pi 5).
 *
 * Build: gcc -O2 -D_FILE_OFFSET_BITS=64 -o xmas_menu xmas_menu.c
 * Run:   sudo ./xmas_menu
 */
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define CARRIER_HZ 433970000.0
#define T_US       397
#define REPEATS    10

#define CM_PASSWD  0x5A000000u
#define CM_GP0CTL  (0x70 / 4)
#define CM_GP0DIV  (0x74 / 4)

static volatile uint32_t *gpio, *clk;
static volatile sig_atomic_t stop;

static void on_signal(int s) { (void)s; stop = 1; }

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static uint32_t peripheral_base(void)
{
    unsigned char b[12];
    FILE *f = fopen("/proc/device-tree/soc/ranges", "rb");
    if (!f || fread(b, 1, sizeof b, f) != sizeof b) {
        fprintf(stderr, "Cannot read peripheral address\n");
        exit(1);
    }
    fclose(f);
    uint32_t base = be32(b + 4);
    return base ? base : be32(b + 8);   /* Pi 4 uses the second form */
}

static volatile uint32_t *map(int fd, uint32_t addr)
{
    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, addr);
    if (p == MAP_FAILED) { perror("mmap"); exit(1); }
    return p;
}

/* GPIO4 function: ALT0 (4) = clock out, 1 = plain output */
static void pin_mode(uint32_t mode)
{
    gpio[0] = (gpio[0] & ~(7u << 12)) | (mode << 12);
}

static void carrier(int on) { pin_mode(on ? 4 : 1); }

static void clock_stop(void)
{
    clk[CM_GP0CTL] = CM_PASSWD | (clk[CM_GP0CTL] & 0x70F & ~(1u << 4));
    for (int i = 0; i < 1000 && (clk[CM_GP0CTL] & (1u << 7)); i++)
        usleep(10);
    if (clk[CM_GP0CTL] & (1u << 7))
        clk[CM_GP0CTL] = CM_PASSWD | (1u << 5);  /* kill */
    usleep(100);
}

static void clock_start(double plld_hz)
{
    double div = plld_hz / (CARRIER_HZ / 3.0);
    uint32_t divi = (uint32_t)div;
    uint32_t divf = (uint32_t)((div - divi) * 4096.0 + 0.5);

    clock_stop();
    clk[CM_GP0DIV] = CM_PASSWD | (divi << 12) | divf;
    usleep(10);
    clk[CM_GP0CTL] = CM_PASSWD | (1u << 9) | 6;            /* MASH 1, PLLD */
    usleep(10);
    clk[CM_GP0CTL] = CM_PASSWD | (1u << 9) | (1u << 4) | 6; /* enable */
}

static uint64_t now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + t.tv_nsec / 1000;
}

static void pulse(int high_t, int low_t)
{
    uint64_t end = now_us() + high_t * T_US;
    carrier(1);
    while (now_us() < end) ;
    end += low_t * T_US;
    carrier(0);
    while (now_us() < end) ;
}

static const struct { const char *name; uint32_t code; } actions[] = {
    { "OFF",           0x681703 },
    { "ON",            0x681701 },
    { "Steady W W",    0x681707 },
    { "Steady MLT",    0x681708 },
    { "Slow Fade W/M", 0x681709 },
    { "Fast Fade W/M", 0x68170A },
    { "Fade W W",      0x68170B },
    { "Fade MLT",      0x68170C },
    { "Sparkle W W",   0x68170D },
    { "Sparkle MLT",   0x68170E },
    { "Demo",          0x68170F },
};
#define N_ACTIONS ((int)(sizeof actions / sizeof actions[0]))

static void transmit(uint32_t code, double plld)
{
    struct sched_param fast = { .sched_priority = 50 };
    struct sched_param normal = { .sched_priority = 0 };

    sched_setscheduler(0, SCHED_FIFO, &fast);   /* steadier timing */
    clock_start(plld);

    for (int r = 0; r < REPEATS && !stop; r++) {
        for (int i = 23; i >= 0; i--) {
            if (code & (1u << i)) pulse(3, 1);
            else                  pulse(1, 3);
        }
        pulse(1, 31);           /* sync */
    }

    carrier(0);
    clock_stop();
    sched_setscheduler(0, SCHED_OTHER, &normal);
}

static void show_menu(void)
{
    printf("\n--- Christmas tree ---\n");
    for (int i = 0; i < N_ACTIONS; i++)
        printf("%3d) %s\n", i + 1, actions[i].name);
    printf("  q) Quit\n> ");
    fflush(stdout);
}

int main(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("/dev/mem (use sudo)"); return 1; }

    uint32_t base = peripheral_base();
    gpio = map(fd, base + 0x200000);
    clk  = map(fd, base + 0x101000);
    double plld = (base == 0xFE000000u) ? 750e6 : 500e6;

    /* no SA_RESTART, so Ctrl+C also interrupts the input prompt */
    struct sigaction sa = { .sa_handler = on_signal };
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    gpio[0x28 / 4] = 1u << 4;   /* output latch low */
    carrier(0);

    char line[64];
    while (!stop) {
        show_menu();
        if (!fgets(line, sizeof line, stdin) || line[0] == 'q')
            break;

        char *end;
        long n = strtol(line, &end, 10);
        if (end == line || (*end && !strchr(" \r\n", *end)) ||
            n < 1 || n > N_ACTIONS) {
            printf("Enter a number from 1 to %d, or q.\n", N_ACTIONS);
            continue;
        }

        printf("Sending %s...\n", actions[n - 1].name);
        fflush(stdout);
        transmit(actions[n - 1].code, plld);
    }

    carrier(0);
    clock_stop();
    printf("\n");
    return 0;
}
