//we generate commodity prices and puts them in shared memory using producer.cpp.
// prod 1 gold, 2 silver, 3 cotton
#include <iostream>
#include <iomanip>
#include <sstream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <cctype>
#include <cerrno>
#include <random>
#include <thread>
#include <chrono>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <semaphore.h>

using namespace std;

const char *SHM_NAME = "/shared_memory";
const char *MUTEX_NAME = "/mutex";
const char *EMPTY_NAME = "/empty"; //counts empty psotition
const char *FULL_NAME = "/full"; //count occupied position
//the information stored in one buffer
struct PriceItem
{
    char commodity[11]; //hena i added extra char for '\0'
    double price;
};
struct SharedData //circular buffer info
{
    int in; //position where producer insert an item
    int out;
    int bufferSize;
    int padding; //help in align the buffer correctly in memory
};

// Print a message with the current time to stderr.
void printLog(string commodity, string message)
{
    time_t now = time(NULL);
    tm *localTime = localtime(&now);

    cerr << put_time(localTime, "%Y/%m/%d %H:%M:%S")
         << " " << commodity << ": " << message << endl;
}

//argc is number of command line arguments
//argv is the actual arguments
int main(int argc, char *argv[])
{
    if (argc != 6)
    {
        cerr << "Please enter all 5 arguments!\n";
        return 1;
    }
    string commodity = argv[1];
    double mean = atof(argv[2]); //text into float
    double standardDeviation = atof(argv[3]);
    int sleepTime = atoi(argv[4]); //text into int
    int bufferSize = atoi(argv[5]);

    for (int i = 0; i < commodity.length(); i++)
    {
        commodity[i] = toupper(commodity[i]);
    }
    string names[11] = {
        "ALUMINIUM", "COPPER", "COTTON", "CRUDEOIL", "GOLD",
        "LEAD", "MENTHAOIL", "NATURALGAS", "NICKEL", "SILVER", "ZINC"
    };
    bool validCommodity = false;
    for (int i = 0; i < 11; i++)
    {
        if (commodity == names[i])
        {
            validCommodity = true;
        }
    }

    if (!validCommodity || commodity.length() > 10 ||
        standardDeviation <= 0 || sleepTime < 0 || bufferSize <= 0)
    {
        cerr << "wrong arguments\n";
        return 1;
    }

    // open the mutex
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

    int shm_fd = shm_open(SHM_NAME, O_CREAT | O_EXCL | O_RDWR, 0666); //creating shared mem
    bool firstProducer = false;

    if (shm_fd != -1)
    {
        firstProducer = true;
    }
    else if (errno == EEXIST) //another producer has created it
    {
        shm_fd = shm_open(SHM_NAME, O_RDWR, 0666);
    }

    if (shm_fd == -1)
    {
        perror("shm_open");
        sem_post(mutex);
        sem_close(mutex);
        return 1;
    }
    int memorySize = sizeof(SharedData) + bufferSize * sizeof(PriceItem);
    bool setupOK = true;

    if (firstProducer)
    {
        if (ftruncate(shm_fd, memorySize) == -1) //ftruncate() sets the size of the shared-memory object.
        {
            perror("ftruncate");
            setupOK = false;
        }
    }
    else
    {
        // Check if this producer uses the same buffer size.
        struct stat info;
        if (fstat(shm_fd, &info) == -1 || info.st_size != memorySize)
        {
            cerr << "every producers must use the same buffer size\n";
            setupOK = false;
        }
    }

    void *memory = MAP_FAILED;
    SharedData *shared = NULL;
    PriceItem *buffer = NULL;

    if (setupOK)
    {   //mmap() maps shared memory into the process's address space
        memory = mmap(NULL, memorySize, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);

        if (memory == MAP_FAILED)
        {
            perror("mmap");
            setupOK = false;
        }
        else
        {
            shared = (SharedData *)memory;
            buffer = (PriceItem *)((char *)memory + sizeof(SharedData));

            if (firstProducer)
            {
                //set the first and last positions of the circular buffer.
                shared->in = 0;
                shared->out = 0;
                shared->bufferSize = bufferSize;
                shared->padding = 0;

                //start new empty and full semaphores for this IPC session.
                sem_unlink(EMPTY_NAME);
                sem_unlink(FULL_NAME);
            }
            else if (shared->bufferSize != bufferSize)
            {
                cerr << "use the same buffer size for all producers\n";
                setupOK = false;
            }
        }
    }

    // Open or create the empty and full semaphores.
    sem_t *empty = SEM_FAILED;
    sem_t *full = SEM_FAILED;

    if (setupOK && firstProducer)
    {
        empty = sem_open(EMPTY_NAME, O_CREAT | O_EXCL, 0666, bufferSize);
        full = sem_open(FULL_NAME, O_CREAT | O_EXCL, 0666, 0);
    }
    else if (setupOK)
    {
        empty = sem_open(EMPTY_NAME, 0);
        full = sem_open(FULL_NAME, 0);
    }

    if (setupOK && (empty == SEM_FAILED || full == SEM_FAILED))
    {
        perror("sem_open empty/full");
        setupOK = false;
    }

    sem_post(mutex);
    close(shm_fd);

    if (!setupOK)
    {
        if (memory != MAP_FAILED)
        {
            munmap(memory, memorySize);
        }

        if (empty != SEM_FAILED)
            sem_close(empty);
        if (full != SEM_FAILED)
            sem_close(full);

        if (firstProducer)
        {
            shm_unlink(SHM_NAME);
            sem_unlink(EMPTY_NAME);
            sem_unlink(FULL_NAME);
        }

        sem_close(mutex);
        return 1;
    }


    default_random_engine generator(time(NULL) + getpid());
    normal_distribution<double> distribution(mean, standardDeviation);

    cerr << "Producer " << commodity << " is running.\n";

    while (true)
    {

        double price = distribution(generator);

        stringstream priceText;
        priceText << fixed << setprecision(2) << price;

        printLog(commodity, "generating a new value " + priceText.str());
        printLog(commodity, "trying to get mutex on shared buffer");


        if (sem_wait(empty) == -1)
        {
            perror("sem_wait empty");
            break;
        }


        if (sem_wait(mutex) == -1)
        {
            perror("sem_wait mutex");
            sem_post(empty);
            break;
        }


        int position = shared->in;
        strcpy(buffer[position].commodity, commodity.c_str());
        buffer[position].price = price;


        shared->in = (shared->in + 1) % bufferSize;

        //unlock the buffer and tell consumer that an item is ready.
        sem_post(mutex);
        sem_post(full);

        printLog(commodity, "placing " + priceText.str() + " on shared buffer");
        printLog(commodity, "sleeping for " + to_string(sleepTime) + " ms");


        this_thread::sleep_for(chrono::milliseconds(sleepTime));
    }

    munmap(memory, memorySize);
    sem_close(mutex);
    sem_close(empty);
    sem_close(full);

    return 0;
}

