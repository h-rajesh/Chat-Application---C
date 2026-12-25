FROM gcc:14

WORKDIR /app

COPY . .

RUN gcc -std=c11 -O2 -pthread src/server.c -o chat_server

CMD ["./chat_server"]