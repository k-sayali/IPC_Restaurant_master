CC = gcc
CFLAGS = -Wall


all: cook waiter customer


cook: cook.c barfoobar.h
	$(CC) $(CFLAGS) -o cook cook.c


waiter: waiter.c barfoobar.h
	$(CC) $(CFLAGS) -o waiter waiter.c


customer: customer.c barfoobar.h
	$(CC) $(CFLAGS) -o customer customer.c


db: gencustomers.c
	$(CC) $(CFLAGS) -o gencustomers gencustomers.c
	./gencustomers > customers.txt


clean:
	rm -f cook waiter customer gencustomers customers.txt

