/* selftest.c - exercise the hand-written shim layer against a real file. */
#include <Portfolio.h>
#include <blockfile.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    BlockFile bf;
    Item req, it;
    unsigned char buf[8];
    int i;

    if (argc < 2) {
        printf("usage: selftest <file>\n");
        return 2;
    }

    memset(&bf, 0, sizeof bf);
    if (OpenBlockFile(argv[1], &bf) < 0) {
        printf("OpenBlockFile FAILED\n");
        return 1;
    }
    printf("open ok: size=%u blocksize=%u device=%d\n",
           (unsigned)bf.fStatus.fs_ByteCount,
           (unsigned)bf.fStatus.fs.ds_DeviceBlockSize,
           (int)bf.fDevice);

    req = CreateBlockFileIOReq(bf.fDevice, 0);
    if (AsynchReadBlockFile(&bf, req, buf, 8, 0) < 0) {
        printf("AsynchReadBlockFile FAILED\n");
    } else {
        printf("first 8:");
        for (i = 0; i < 8; i++)
            printf(" %02x", buf[i]);
        printf("\n");
    }
    WaitReadDoneBlockFile(req);
    CloseBlockFile(&bf);

    it = CreateSizedItem(0x1234, 0, 64);
    printf("item handle=%d lookup=%p\n", (int)it, LookupItem(it));
    DeleteItem(it);
    printf("after delete lookup=%p\n", LookupItem(it));
    return 0;
}
