#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "thread.h"

#include "ltr303.h"

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define NS_PER_SECOND 1000000000LL
#define THRESHOLD 300
#define THREAD_COUNT 3

struct thread_config {
    int64_t period_ns;
    const char *name;
};

struct shared_data {
    pthread_mutex_t mutex;
    bool stop;
    bool failed;
    bool have_sample;
    uint16_t ch0;
    uint16_t ch1;
    int64_t min_latency;
    int64_t max_latency;
    uint64_t latency_count;
};

// Denna globala variabel delas av trådarna och skyddas av mutexen.
static struct shared_data data;
static pthread_t threads[THREAD_COUNT];
static size_t threads_created;
// Perioderna är producer 100 ms, larm 250 ms och consumer 2 sekunder.
static struct thread_config configs[THREAD_COUNT] = {
    { 100000000LL, "Producer" },
    { 250000000LL, "Larm" },
    { 2000000000LL, "Consumer" }
};

static void add_ns(struct timespec *time, int64_t nanoseconds)
{
    time->tv_sec += nanoseconds / NS_PER_SECOND;
    time->tv_nsec += nanoseconds % NS_PER_SECOND;
    if (time->tv_nsec >= NS_PER_SECOND) {
        time->tv_sec++;
        time->tv_nsec -= NS_PER_SECOND;
    }
}

static int64_t difference_ns(const struct timespec *a,
                             const struct timespec *b)
{
    return ((int64_t)a->tv_sec - b->tv_sec) * NS_PER_SECOND
           + a->tv_nsec - b->tv_nsec;
}

// Skrivs ut ett fel och stoppa alla trådar om något går fel.
static void fail_locked(const char *operation, int error_number)
{
    data.stop = true;
    data.failed = true;
    fprintf(stderr, "%s: %s\n", operation, strerror(error_number));
}

static bool is_stopping(void)
{
    pthread_mutex_lock(&data.mutex);
    bool stopping = data.stop;
    pthread_mutex_unlock(&data.mutex);
    return stopping;
}

// Flytta deadline framåt en period och vänta exakt till den absoluta tiden.
static bool wait_for_period(const struct thread_config *config,
                            struct timespec *deadline)
{
    add_ns(deadline, config->period_ns);

    int error_number;
    do {
        error_number = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME,
                                       deadline, NULL);
    } while (error_number == EINTR);

    if (error_number != 0) {
        pthread_mutex_lock(&data.mutex);
        fail_locked(config->name, error_number);
        pthread_mutex_unlock(&data.mutex);
        return false;
    }
    return !is_stopping();
}

// Producer läser sensordata och sparar ett nytt gemensamt mätvärde.
static void *producer(void *argument)
{
    const struct thread_config *config = argument;
    struct timespec deadline;

    if (clock_gettime(CLOCK_MONOTONIC, &deadline) != 0) {
        pthread_mutex_lock(&data.mutex);
        fail_locked("Producer: clock_gettime", errno);
        pthread_mutex_unlock(&data.mutex);
        return NULL;
    }

    while (wait_for_period(config, &deadline)) {
        // Beräkna hur nära eller hur sent tråden väcktes jämfört med deadline.
        struct timespec actual;
        if (clock_gettime(CLOCK_MONOTONIC, &actual) != 0) {
            pthread_mutex_lock(&data.mutex);
            fail_locked("Producer: clock_gettime", errno);
            pthread_mutex_unlock(&data.mutex);
            break;
        }

        int64_t latency = difference_ns(&actual, &deadline);
        // All åtkomst till den delade datan görs under mutexen.
        pthread_mutex_lock(&data.mutex);
        if (data.stop) {
            pthread_mutex_unlock(&data.mutex);
            break;
        }

        if (data.latency_count == 0 || latency < data.min_latency) {
            data.min_latency = latency;
        }
        if (data.latency_count == 0 || latency > data.max_latency) {
            data.max_latency = latency;
        }
        data.latency_count++;

        errno = 0;
        // Läser CH0, som mäter synligt ljus tillsammans med IR.
        uint16_t ch0 = sample_data_ch0();
        if (errno != 0) {
            fail_locked("Producer: läsning av CH0", errno);
            pthread_mutex_unlock(&data.mutex);
            break;
        }

        errno = 0;
        // Läser CH1, som framför allt mäter IR-ljus.
        uint16_t ch1 = sample_data_ch1();
        if (errno != 0) {
            fail_locked("Producer: läsning av CH1", errno);
            pthread_mutex_unlock(&data.mutex);
            break;
        }

        // Publicera båda värdena som ett nytt gemensamt prov.
        data.ch0 = ch0;
        data.ch1 = ch1;
        data.have_sample = true;
        pthread_mutex_unlock(&data.mutex);
    }

    return NULL;
}

// Larmtråden jämför ljusnivån med gränsvärdet 300.
static void *alarm_thread(void *argument)
{
    const struct thread_config *config = argument;
    struct timespec deadline;
    bool previous_dark = false;
    bool have_previous_state = false;

    if (clock_gettime(CLOCK_MONOTONIC, &deadline) != 0) {
        pthread_mutex_lock(&data.mutex);
        fail_locked("Larm: clock_gettime", errno);
        pthread_mutex_unlock(&data.mutex);
        return NULL;
    }

    while (wait_for_period(config, &deadline)) {
        pthread_mutex_lock(&data.mutex);
        if (data.stop) {
            pthread_mutex_unlock(&data.mutex);
            break;
        }
        if (data.have_sample) {
            bool dark = data.ch0 < THRESHOLD;
            // Skriv bara MÖRKT/LJUST när läget ändras.
            if (!have_previous_state || dark != previous_dark) {
                puts(dark ? "MÖRKT" : "LJUST");
                previous_dark = dark;
                have_previous_state = true;
            }
        }
        pthread_mutex_unlock(&data.mutex);
    }

    return NULL;
}

// Consumer skriver ut senaste mätning och den nuvarande gain-inställningen.
static void *consumer(void *argument)
{
    const struct thread_config *config = argument;
    struct timespec deadline;

    if (clock_gettime(CLOCK_MONOTONIC, &deadline) != 0) {
        pthread_mutex_lock(&data.mutex);
        fail_locked("Consumer: clock_gettime", errno);
        pthread_mutex_unlock(&data.mutex);
        return NULL;
    }

    while (wait_for_period(config, &deadline)) {
        pthread_mutex_lock(&data.mutex);
        if (data.stop) {
            pthread_mutex_unlock(&data.mutex);
            break;
        }
        if (data.have_sample) {
            errno = 0;
            // Gain läses från sensorns kontrollregister.
            int32_t gain = get_gain();
            if (gain < 0) {
                fail_locked("Consumer: läsning av gain",
                            errno != 0 ? errno : -gain);
                pthread_mutex_unlock(&data.mutex);
                break;
            }
            printf("CH0: %" PRIu16 "  CH1: %" PRIu16 "  Gain: %" PRId32 "x\n",
                   data.ch0, data.ch1, gain);
        }
        pthread_mutex_unlock(&data.mutex);
    }

    return NULL;
}

// Konfigurerar en tråd för SCHED_FIFO med en angiven prioritet.
static int configure_thread(pthread_attr_t *attributes, int priority)
{
    struct sched_param scheduling = { .sched_priority = priority };
    int error_number = pthread_attr_init(attributes);
    if (error_number != 0) {
        return error_number;
    }

    error_number = pthread_attr_setinheritsched(attributes,
                                                PTHREAD_EXPLICIT_SCHED);
    if (error_number == 0) {
        error_number = pthread_attr_setschedpolicy(attributes, SCHED_FIFO);
    }
    if (error_number == 0) {
        error_number = pthread_attr_setschedparam(attributes, &scheduling);
    }
    if (error_number != 0) {
        pthread_attr_destroy(attributes);
    }
    return error_number;
}

// Skapar shared-mutexen som skyddar den gemensamma informationen.
int workers_init(void)
{
    pthread_mutexattr_t attributes;
    int error_number = pthread_mutexattr_init(&attributes);
    if (error_number != 0) {
        return error_number;
    }

    error_number = pthread_mutexattr_setprotocol(&attributes,
                                                 PTHREAD_PRIO_INHERIT);
    if (error_number == 0) {
        error_number = pthread_mutex_init(&data.mutex, &attributes);
    }
    pthread_mutexattr_destroy(&attributes);
    return error_number;
}

// Skapar tre periodiska trådar med prioriteterna 80, 70 och 60.
int workers_start(void)
{
    static void *(*const functions[THREAD_COUNT])(void *) = {
        producer, alarm_thread, consumer
    };
    static const int priorities[THREAD_COUNT] = { 80, 70, 60 };

    for (size_t i = 0; i < THREAD_COUNT; i++) {
        pthread_attr_t attributes;
        int error_number = configure_thread(&attributes, priorities[i]);
        if (error_number != 0) {
            return error_number;
        }

        error_number = pthread_create(&threads[i], &attributes,
                                      functions[i], &configs[i]);
        int destroy_error = pthread_attr_destroy(&attributes);
        if (error_number != 0) {
            return error_number;
        }
        threads_created++;
        if (destroy_error != 0) {
            return destroy_error;
        }
    }
    return 0;
}

// Begär att alla trådar ska avslutas, även om de väntar på sin nästa period.
void workers_request_stop(void)
{
    pthread_mutex_lock(&data.mutex);
    data.stop = true;
    pthread_mutex_unlock(&data.mutex);
}

bool workers_stopping(void)
{
    return is_stopping();
}

// Uppdaterar gain under samma mutex som de övriga sensordataoperationerna.
int workers_set_gain(uint8_t gain_code, int32_t *gain_factor)
{
    if (gain_code > 7 || gain_code == 4 || gain_code == 5) {
        return EINVAL;
    }

    pthread_mutex_lock(&data.mutex);
    if (data.stop) {
        pthread_mutex_unlock(&data.mutex);
        return ECANCELED;
    }

    if (set_gain(gain_code) < 0) {
        int error_number = errno != 0 ? errno : EIO;
        data.stop = true;
        data.failed = true;
        pthread_mutex_unlock(&data.mutex);
        return error_number;
    }

    errno = 0;
    int32_t actual_gain = get_gain();
    if (actual_gain < 0) {
        int error_number = errno != 0 ? errno : -actual_gain;
        data.stop = true;
        data.failed = true;
        pthread_mutex_unlock(&data.mutex);
        return error_number;
    }

    *gain_factor = actual_gain;
    pthread_mutex_unlock(&data.mutex);
    return 0;
}

// Väntar tills alla skapade trådar har avslutats.
int workers_join(void)
{
    int result = 0;
    for (size_t i = 0; i < threads_created; i++) {
        int error_number = pthread_join(threads[i], NULL);
        if (error_number != 0 && result == 0) {
            result = error_number;
        }
    }
    if (result == 0) {
        threads_created = 0;
    }
    return result;
}

// Kontrollerar om någon tråd har satt felstatus.
bool workers_failed(void)
{
    pthread_mutex_lock(&data.mutex);
    bool failed = data.failed;
    pthread_mutex_unlock(&data.mutex);
    return failed;
}

// Skriver ut minsta, största och genomsnittliga tidsavvikelse för producer.
void workers_print_statistics(void)
{
    pthread_mutex_lock(&data.mutex);
    uint64_t count = data.latency_count;
    int64_t min = data.min_latency;
    int64_t max = data.max_latency;
    pthread_mutex_unlock(&data.mutex);

    if (count == 0) {
        puts("Ingen producer-latens kunde mätas.");
        return;
    }

    printf("Producer-latens (%" PRIu64 " körningar): "
           "min %.3f ms, max %.3f ms, jitter %.3f ms\n",
           count, min / 1000000.0, max / 1000000.0,
           (max - min) / 1000000.0);
}

// Frigör den mutex som skapades i workers_init().
int workers_destroy(void)
{
    return pthread_mutex_destroy(&data.mutex);
}
