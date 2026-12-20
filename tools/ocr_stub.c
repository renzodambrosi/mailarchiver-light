/* Compile as a console executable and pass its path to test_ocr_queue.py. */
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    if (!strcmp(argv[1], "--list-langs")) { puts("eng"); return 0; }
    FILE *f=fopen(argv[1],"rb");
    if (!f) return 1;
    char data[10]={0};
    fread(data,1,sizeof data-1,f);
    fclose(f);
    if (!strcmp(data,"hang")) {
#ifdef _WIN32
        Sleep(60000);
#else
        sleep(60);
#endif
        return 2;
    }
    if (!strcmp(data,"bad")) { fputs("broken image\n",stderr);return 1; }
    fputs("diagnostic only\n",stderr);
    puts("ARCHIVE TEST 1234");
    return 0;
}
