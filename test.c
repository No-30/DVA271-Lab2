#define _POSIX_C_SOURCE 200809L

#include "ltr303.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <unistd.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <stdatomic.h>
#include <stdbool.h>

int data = 0;

// Mutex som skyddar data
pthread_mutex_t lock;

// Flagga för att styra trådarna
atomic_bool running = true;

// Registerkoderna i ordning efter faktisk integrationstid, kortast först.
static const uint8_t integration_codes[] = {1, 0, 4, 2, 5, 6, 7, 3};
// De sex unika mättakterna, från 50 ms till 2 s.
static const uint8_t measurement_codes[] = {0, 1, 2, 3, 4, 5};
static const uint8_t gain_codes[] = {1, 2, 4, 8, 1, 1, 48, 96};

// Indexet i tabellerna motsvarar kodvärdet i sensorns register.
static const uint16_t integration_time_ms[8] = {
    100, 50, 200, 400, 150, 250, 300, 350
};
static const uint16_t measurement_rate_ms[8] = {
    50, 100, 200, 500, 1000, 2000, 2000, 2000
};
static const char *gain_names[8] = {
    "1x", "2x", "4x", "8x", "reserverad1", "reserverad2", "48x", "96x",
};

// Returnerar 0 om båda kanalerna kunde läsas, annars -1.
static int show_sensor_data(void)
{
    // Båda kanalerna är råa 16-bitars värden; de är inte omräknade till lux.
    uint16_t ch0 = sample_data_ch0();
    if (errno != 0) {
        perror("Läsning av CH0");
        return -1;
    }

    uint16_t ch1 = sample_data_ch1();
    if (errno != 0) {
        perror("Läsning av CH1");
        return -1;
    }

    printf("CH0 (synligt ljus + IR): %" PRIu16
           "   CH1 (IR): %" PRIu16 "\n", ch0, ch1);
    return 0;
}

// Visar ett mätvärde per mättakt. select() väntar på Enter under tiden,
// så användaren kan återvända till menyn utan att stoppa programmet.
// Returnerar 0 vid Enter/EOF och -1 vid läsfel.
static int show_sensor_data_continuously(uint8_t measurement_code)
{
    puts("Visar ljusdatan. Tryck Enter för att återgå till menyn.");

    while (1) {
        if (show_sensor_data() < 0) {
            return -1;
        }

        // Välj väntetid utifrån den mättakt som sensorn använder just nu.
        uint16_t interval_ms = measurement_rate_ms[measurement_code];
        struct timeval timeout = {
            .tv_sec = interval_ms / 1000,
            .tv_usec = (interval_ms % 1000) * 1000
        };
        // select() bevakar tangentbordet medan nästa mätning väntar.
        fd_set input;
        FD_ZERO(&input);
        FD_SET(STDIN_FILENO, &input);

        int input_ready = select(STDIN_FILENO + 1, &input, NULL, NULL, &timeout);
        if (input_ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("Väntan på nästa mätning");
            return -1;
        }
        if (input_ready > 0) {
            // Läs raden som väckte select() och gå tillbaka till huvudmenyn.
            char line[64];
            if (fgets(line, sizeof(line), stdin) == NULL) {
                return 0;
            }
            return 0;
        }
    }
}

// Producenttråd
void *producer_thread(void *arg) {
    while (running) {

        // Lås mutex
        pthread_mutex_lock(&lock);

        printf("Producer thread: producing new data\n");

        // Skapa ett slumpat värde mellan 1 och 10
        data = 1 + (rand() % 10);

        // Lås upp mutex
        pthread_mutex_unlock(&lock);

        // Sov mellan 1 och 10 sekunder
        sleep(1 + (rand() % 10));
    }

    return NULL;
}

// Konsumenttråd
void *consumer_thread(void *arg) {
    while (running) {

        // Lås mutex
        pthread_mutex_lock(&lock);

        // Läs och skriv ut delad data
        printf("Consumer thread: data = %d\n", data);

        // Lås upp mutex
        pthread_mutex_unlock(&lock);

        // Sov 1 sekund
        sleep(1);
    }

    return NULL;
}


int main(void)
{
    /*// Initieringen öppnar I2C-adaptern och ställer sensorns standardvärden.
    if (init(1) < 0) {
        perror("Initiering av LTR-303");
        return 1;
    }

    // Håll reda på de senast skrivna koderna så menyn kan visa och ändra dem.
    // Standardvärdena motsvarar 100 ms, 500 ms och gain 1x.
    uint8_t integration_code = 0;
    uint8_t measurement_code = 3;
    uint8_t gain_code = 0;

    int16_t ch0, ch1;
    int32_t data_is_valid = 0;

    while(1) {
        
        ch0 = sample_data_ch0();
        ch1 = sample_data_ch1();
        data_is_valid = data_valid();
        if(data_is_valid < 0) {
            perror("Läsning av CH0 eller CH1");
            return 1;
        }

        
        gain_code = get_gain();
        printf("CH0: %d, CH1: %d, Gain: %s \nCH0: %d, 1x: %d\n\n", ch0, ch1, gain_names[gain_code], ch0, ch0/gain_codes[gain_code]);
        if (ch0 == UINT16_MAX || ch1 == UINT16_MAX) {
            perror("Läsning av CH0 eller CH1");
            return 1;
        }

        if(gain_code < 0) {
            perror("Läsning av gain");
            return 1;
        }
        if(ch0 < 1000 && data_is_valid > 0) {
            //printf("Låg ljusnivå, öka gain.\n");
            if(gain_code < 7) {
                if(gain_code == 3 || gain_code == 4) {
                    gain_code+=2;
                    //printf("Gain ökas till 48x.\n");
                }
                gain_code++;
                set_gain(gain_code);
            }
        }
        else if(ch0 > 3000 || data_is_valid < 1) {
            //printf("Hög ljusnivå, minska gain.\n");
            if(gain_code > 0) {
                if(gain_code == 6 || gain_code == 5 || gain_code == 4) {
                    gain_code-=2;
                    //printf("Gain minskar till 8x.\n");
                }
                gain_code--;
                set_gain(gain_code);
            }
        }
        sleep(1);
    }*/

    pthread_t producer;
    pthread_t consumer;

    // Starta slumpgeneratorn
    srand(time(NULL));

    // Initiera mutex
    pthread_mutex_init(&lock, NULL);

    // Skapa trådarna
    pthread_create(&producer, NULL, producer_thread, NULL);
    pthread_create(&consumer, NULL, consumer_thread, NULL);

    // Kör programmet i 30 sekunder
    sleep(30);

    // Be trådarna att avsluta
    running = false;

    // Vänta tills trådarna är klara
    pthread_join(producer, NULL);
    pthread_join(consumer, NULL);

    // Ta bort mutex
    pthread_mutex_destroy(&lock);

    printf("Main done. Bye.\n");

    return 0;
}
