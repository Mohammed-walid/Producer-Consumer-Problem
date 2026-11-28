all: producer consumer

producer: producer.cpp
	g++ -std=c++11 producer.cpp -o producer -pthread -lrt

consumer: consumer.cpp
	g++ -std=c++11 consumer.cpp -o consumer -pthread -lrt

clean:
	rm -f producer consumer
	rm -f /dev/shm/pc_shared_memory
	rm -f /dev/shm/sem.pc_mutex /dev/shm/sem.pc_empty /dev/shm/sem.pc_full

.PHONY: all clean
