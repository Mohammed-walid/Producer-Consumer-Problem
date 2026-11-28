//reads prices from shared memory and displays the dashboard
#include <iostream>
#include <iomanip>
#include <string>
#include <cstring>
#include <cstdlib>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <semaphore.h>

using namespace std;
const char *SHM_NAME = "/shared_memory";
const char *MUTEX_NAME = "/mutex";
const char *EMPTY_NAME = "/empty";
const char *FULL_NAME = "/full";


struct PriceItem
{
    char commodity[11];
    double price;
};

struct SharedData
{
    int in;
    int out;
    int bufferSize;
    int padding;
};

void displayDashboard(string names[], double currentPrice[], double averagePrice[],
                      double oldPrice[], double oldAverage[], bool hasPrevious[])
{

    cout << "\033[H\033[2J"; //terminal cleaning
    cout << "| Currency       | Price       | AvgPrice           |\n";
    for (int i = 0; i < 11; i++)
    {
        string priceArrow = "";
        string averageArrow = "";

        if (hasPrevious[i])
        {
            if (currentPrice[i] > oldPrice[i])
                priceArrow = " ↑";
            else if (currentPrice[i] < oldPrice[i])
                priceArrow = " ↓";

            if (averagePrice[i] > oldAverage[i])
                averageArrow = " ↑";
            else if (averagePrice[i] < oldAverage[i])
                averageArrow = " ↓";
        }

        cout << "| " << left << setw(14) << names[i]
             << " | " << right << fixed << setprecision(2)
             << setw(8) << currentPrice[i] << left << setw(3) << priceArrow
             << " | " << right << setw(8) << averagePrice[i]
             << left << setw(9) << averageArrow << " |\n";
    }

    cout << "\n";
    cout << flush;
}

int main(int argc, char *argv[])
{

    if (argc != 2)
    {
        cerr << "Please enter the buffer size\n";
        return 1;
    }

    int bufferSize = atoi(argv[1]);
    if (bufferSize <= 0)
    {
        cout << "buffer size must be greater than zero\n";
        return 1;
    }

    sem_t *mutex = sem_open(MUTEX_NAME, O_CREAT, 0666, 1);
    if (mutex == SEM_FAILED)
    {
        perror("sem_open mutex");
        return 1;
    }

    if (sem_wait(mutex) == -1)
    {
        perror("sem_wait mutex");
        sem_close(mutex);
        return 1;
    }

    int shm_fd = shm_open(SHM_NAME, O_RDWR, 0666);
    if (shm_fd == -1)
    {
        cout << "start a producer before starting the consumer\n";
        sem_post(mutex);
        sem_close(mutex);
        return 1;
    }

    int memorySize = sizeof(SharedData) + bufferSize * sizeof(PriceItem);

    struct stat info;
    if (fstat(shm_fd, &info) == -1 || info.st_size != memorySize)
    {
        cout << "use the same buffer size as the producer\n";
        close(shm_fd);
        sem_post(mutex);
        sem_close(mutex);
        return 1;
    }

    void *memory = mmap(NULL, memorySize, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    close(shm_fd);

    if (memory == MAP_FAILED)
    {
        perror("mmap");
        sem_post(mutex);
        sem_close(mutex);
        return 1;
    }

    SharedData *shared = (SharedData *)memory;
    PriceItem *buffer = (PriceItem *)((char *)memory + sizeof(SharedData));

    if (shared->bufferSize != bufferSize)
    {
        cout << "use the same buffer size as the producer\n";
        munmap(memory, memorySize);
        sem_post(mutex);
        sem_close(mutex);
        return 1;
    }

    sem_t *empty = sem_open(EMPTY_NAME, 0);
    sem_t *full = sem_open(FULL_NAME, 0);

    if (empty == SEM_FAILED || full == SEM_FAILED)
    {
        perror("sem_open empty/full");
        if (empty != SEM_FAILED)
            sem_close(empty);
        if (full != SEM_FAILED)
            sem_close(full);

        munmap(memory, memorySize);
        sem_post(mutex);
        sem_close(mutex);
        return 1;
    }

    sem_post(mutex);

    string names[11] = {
        "ALUMINIUM", "COPPER", "COTTON", "CRUDEOIL", "GOLD",
        "LEAD", "MENTHAOIL", "NATURALGAS", "NICKEL", "SILVER", "ZINC"
    };

    double prices[11][5] = {};
    int numberOfPrices[11] = {};
    int nextPosition[11] = {};
    double currentPrice[11] = {};
    double averagePrice[11] = {};
    double oldPrice[11] = {};
    double oldAverage[11] = {};
    bool hasPrevious[11] = {};


    displayDashboard(names, currentPrice, averagePrice,
                     oldPrice, oldAverage, hasPrevious);

    while (true)
    {

        if (sem_wait(full) == -1)
        {
            perror("sem_wait full");
            break;
        }

        if (sem_wait(mutex) == -1)
        {
            perror("sem_wait mutex");
            sem_post(full);
            break;
        }
        PriceItem newItem = buffer[shared->out];
        shared->out = (shared->out + 1) % bufferSize;
        sem_post(mutex);
        sem_post(empty);

        int position = -1;
        for (int i = 0; i < 11; i++)
        {
            if (strcmp(names[i].c_str(), newItem.commodity) == 0)
            {
                position = i;
                break;
            }
        }

        if (position != -1)
        {
            if (numberOfPrices[position] > 0)
            {
                oldPrice[position] = currentPrice[position];
                oldAverage[position] = averagePrice[position];
                hasPrevious[position] = true;
            }

            currentPrice[position] = newItem.price;

            prices[position][nextPosition[position]] = newItem.price;
            nextPosition[position] = (nextPosition[position] + 1) % 5;

            if (numberOfPrices[position] < 5)
            {
                numberOfPrices[position]++;
            }
            double total = 0;
            for (int i = 0; i < numberOfPrices[position]; i++)
            {
                total = total + prices[position][i];
            }
            averagePrice[position] = total / numberOfPrices[position];
            displayDashboard(names, currentPrice, averagePrice,
                             oldPrice, oldAverage, hasPrevious);
        }
    }
    munmap(memory, memorySize);
    sem_close(mutex);
    sem_close(empty);
    sem_close(full);

    return 0;
}
