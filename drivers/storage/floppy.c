/*
 * floppy.c - the floppy disk driver (the counterpart of NT's flpydisk.sys
 * and fdc.sys): the PC's 82077-style controller at 0x3F0, ISA DMA channel 2,
 * IRQ 6. Drive types come from CMOS register 0x10. Each drive is
 * \Device\Floppy<n> with a drive letter (A:, B:) and holds a FAT12 volume.
 *
 * Requests are done a track side at a time (up to 18 sectors) through a DMA
 * buffer below 16 MB. A disk change (the DIR register) drops cached sectors
 * and asks the file system to mount the new disk on the next open.
 */
#include "../../kernel/inc/apex.h"

#define FDC_DOR     0x3F2
#define FDC_MSR     0x3F4
#define FDC_FIFO    0x3F5
#define FDC_DIR     0x3F7
#define FDC_CCR     0x3F7

#define CMD_SPECIFY     0x03
#define CMD_WRITE       0xC5        /* MT + MFM */
#define CMD_READ        0xE6        /* MT + MFM + SK */
#define CMD_RECALIBRATE 0x07
#define CMD_SENSE_INT   0x08
#define CMD_SEEK        0x0F

typedef struct _FLOPPY_EXTENSION {
    ULONG Drive;                    /* 0 = A:, 1 = B: */
    ULONG Sectors, SectorsPerTrack, Heads, Cylinders;
    UCHAR Gap, DataRate;
    LONG Cylinder;                  /* where the head is, -1 = unknown */
    BOOLEAN Calibrated;
    ULONGLONG EmptyUntil;           /* found empty: say so straight away until then (no motor, no seeks) */
} FLOPPY_EXTENSION, *PFLOPPY_EXTENSION;

static PDRIVER_OBJECT FdDriver;
static volatile ULONG FdIrqs;
static PUCHAR FdBuffer;             /* 18 KB DMA buffer */
static ULONG FdBufferPhys;
static FAST_MUTEX FdLock;
static UCHAR FdMotorOn;
ULONG IoFloppyDriveCount;

/* ------------------------------------------------------------ the controller */
static BOOLEAN FdIsr(PKINTERRUPT Interrupt, PVOID Context)
{
    UNREFERENCED_PARAMETER(Interrupt); UNREFERENCED_PARAMETER(Context);
    FdIrqs++;
    return TRUE;
}

static BOOLEAN FdWaitIrq(ULONG Before, ULONG Ms)
{
    for (ULONG t = 0; t < Ms; t++) {
        if (FdIrqs != Before) return TRUE;
        KeSleepMs(1);
    }
    return FdIrqs != Before;
}

static BOOLEAN FdOut(UCHAR b)
{
    for (int i = 0; i < 20000; i++) {
        if ((READ_PORT_UCHAR(FDC_MSR) & 0xC0) == 0x80) { WRITE_PORT_UCHAR(FDC_FIFO, b); return TRUE; }
        if (i > 100) KeStallExecutionProcessor(10);
    }
    return FALSE;
}

static int FdIn(VOID)
{
    for (int i = 0; i < 20000; i++) {
        if ((READ_PORT_UCHAR(FDC_MSR) & 0xC0) == 0xC0) return READ_PORT_UCHAR(FDC_FIFO);
        if (i > 100) KeStallExecutionProcessor(10);
    }
    return -1;
}

static VOID FdSenseInterrupt(PUCHAR St0, PUCHAR Cyl)
{
    FdOut(CMD_SENSE_INT);
    int a = FdIn(), b = FdIn();
    if (St0) *St0 = (UCHAR)a;
    if (Cyl) *Cyl = (UCHAR)b;
}

static VOID FdMotor(ULONG Drive)
{
    UCHAR want = (UCHAR)(0x10 << Drive);
    if (FdMotorOn == want) return;
    WRITE_PORT_UCHAR(FDC_DOR, (UCHAR)(want | 0x0C | Drive));          /* motor, DMA + IRQ, not reset, select */
    if (!FdMotorOn) KeSleepMs(300);                                    /* spin up */
    FdMotorOn = want;
}

static BOOLEAN FdReset(VOID)
{
    ULONG before = FdIrqs;
    WRITE_PORT_UCHAR(FDC_DOR, 0x00);
    KeStallExecutionProcessor(20);
    WRITE_PORT_UCHAR(FDC_DOR, 0x0C);
    FdMotorOn = 0;
    if (!FdWaitIrq(before, 500)) return FALSE;
    for (int i = 0; i < 4; i++) FdSenseInterrupt(NULL, NULL);
    WRITE_PORT_UCHAR(FDC_CCR, 0);                                       /* 500 kbit/s: 1.44 MB */
    FdOut(CMD_SPECIFY);
    FdOut(0xDF);                                                         /* step rate 3 ms, head unload 240 ms */
    FdOut(0x02);                                                         /* head load 4 ms, DMA */
    return TRUE;
}

static BOOLEAN FdRecalibrate(PFLOPPY_EXTENSION x)
{
    for (int tries = 0; tries < 3; tries++) {
        FdMotor(x->Drive);
        ULONG before = FdIrqs;
        FdOut(CMD_RECALIBRATE);
        FdOut((UCHAR)x->Drive);
        if (!FdWaitIrq(before, 3000)) { DbgPrint("floppy: recalibrate: no interrupt (msr %02x)\n", READ_PORT_UCHAR(FDC_MSR)); continue; }
        UCHAR st0, cyl;
        FdSenseInterrupt(&st0, &cyl);
        if (!(st0 & 0xC0) && cyl == 0) { x->Cylinder = 0; x->Calibrated = TRUE; return TRUE; }
        DbgPrint("floppy: recalibrate: st0 %02x cyl %u\n", st0, cyl);
    }
    x->Cylinder = -1;
    return FALSE;
}

static BOOLEAN FdSeek(PFLOPPY_EXTENSION x, ULONG Cyl, ULONG Head)
{
    if (x->Cylinder == (LONG)Cyl) return TRUE;
    ULONG before = FdIrqs;
    FdOut(CMD_SEEK);
    FdOut((UCHAR)((Head << 2) | x->Drive));
    FdOut((UCHAR)Cyl);
    if (!FdWaitIrq(before, 3000)) return FALSE;
    UCHAR st0, cyl;
    FdSenseInterrupt(&st0, &cyl);
    KeSleepMs(15);                                                       /* head settle */
    if ((st0 & 0xC0) || cyl != Cyl) { x->Cylinder = -1; return FALSE; }
    x->Cylinder = (LONG)Cyl;
    return TRUE;
}

static VOID FdDma(BOOLEAN Write, ULONG Bytes)
{
    WRITE_PORT_UCHAR(0x0A, 0x06);                                        /* mask channel 2 */
    WRITE_PORT_UCHAR(0x0C, 0xFF);                                        /* clear the flip-flop */
    WRITE_PORT_UCHAR(0x04, (UCHAR)FdBufferPhys);
    WRITE_PORT_UCHAR(0x04, (UCHAR)(FdBufferPhys >> 8));
    WRITE_PORT_UCHAR(0x81, (UCHAR)(FdBufferPhys >> 16));
    WRITE_PORT_UCHAR(0x0C, 0xFF);
    WRITE_PORT_UCHAR(0x05, (UCHAR)(Bytes - 1));
    WRITE_PORT_UCHAR(0x05, (UCHAR)((Bytes - 1) >> 8));
    WRITE_PORT_UCHAR(0x0B, Write ? 0x4A : 0x46);                         /* single, memory->device or device->memory */
    WRITE_PORT_UCHAR(0x0A, 0x02);                                        /* unmask */
}

/* one track side: Count sectors from Sector (1-based) */
static NTSTATUS FdTransfer(PFLOPPY_EXTENSION x, BOOLEAN Write, ULONG Cyl, ULONG Head, ULONG Sector, ULONG Count)
{
    NTSTATUS last = STATUS_IO_DEVICE_ERROR;
    for (int tries = 0; tries < 3; tries++) {
        if (tries == 2) { FdReset(); x->Calibrated = FALSE; }
        if (!x->Calibrated && !FdRecalibrate(x)) { last = STATUS_NO_MEDIA_IN_DEVICE; continue; }
        FdMotor(x->Drive);
        if (!FdSeek(x, Cyl, Head)) { x->Calibrated = FALSE; continue; }
        FdDma(Write, Count * 512);
        ULONG before = FdIrqs;
        FdOut(Write ? CMD_WRITE : CMD_READ);
        FdOut((UCHAR)((Head << 2) | x->Drive));
        FdOut((UCHAR)Cyl);
        FdOut((UCHAR)Head);
        FdOut((UCHAR)Sector);
        FdOut(2);                                                        /* 512 bytes */
        FdOut((UCHAR)(Sector + Count - 1));                              /* last sector */
        FdOut(x->Gap);
        FdOut(0xFF);
        if (!FdWaitIrq(before, 3000)) { DbgPrint("floppy: transfer: no interrupt\n"); last = STATUS_NO_MEDIA_IN_DEVICE; FdReset(); x->Calibrated = FALSE; continue; }
        UCHAR r[7];
        for (int i = 0; i < 7; i++) r[i] = (UCHAR)FdIn();
        if (r[0] & 0xC0) DbgPrint("floppy: transfer c%u h%u s%u: st0 %02x st1 %02x st2 %02x\n", Cyl, Head, Sector, r[0], r[1], r[2]);
        if (!(r[0] & 0xC0)) return STATUS_SUCCESS;
        if (r[1] & 0x02) return STATUS_MEDIA_WRITE_PROTECTED;           /* ST1: not writable */
        last = (r[1] & 0x01) ? STATUS_NO_MEDIA_IN_DEVICE : STATUS_IO_DEVICE_ERROR;   /* missing address mark */
        x->Calibrated = FALSE;
    }
    return last;
}

/* a disk change since we last looked: forget the old disk. FALSE = the drive is empty */
static BOOLEAN FdCheckChange(PDEVICE_OBJECT Dev)
{
    PFLOPPY_EXTENSION x = Dev->DeviceExtension;
    FdMotor(x->Drive);
    if (!(READ_PORT_UCHAR(FDC_DIR) & 0x80)) return TRUE;
    CcPurgeDevice(Dev);
    if (Dev->Vpb && (Dev->Vpb->Flags & VPB_MOUNTED)) {
        Dev->Vpb->Flags &= ~VPB_MOUNTED;                                 /* mount whatever is in there next time */
        DbgPrint("floppy: the disk in %c: was changed\n", (CHAR)('A' + x->Drive));
    }
    /* a seek clears the change line when a disk is in */
    x->Calibrated = FALSE;
    FdRecalibrate(x);
    FdSeek(x, 1, 0);
    FdSeek(x, 0, 0);
    return !(READ_PORT_UCHAR(FDC_DIR) & 0x80);              /* still set: nothing in the drive */
}

static NTSTATUS FdIo(PDEVICE_OBJECT Dev, BOOLEAN Write, ULONGLONG Offset, ULONG Length, PUCHAR Buf)
{
    PFLOPPY_EXTENSION x = Dev->DeviceExtension;
    if ((Offset & 511) || (Length & 511)) return STATUS_INVALID_PARAMETER;
    ULONG lba = (ULONG)(Offset / 512), n = Length / 512;
    if (lba + n > x->Sectors) return STATUS_INVALID_PARAMETER;
    /* an empty drive was just checked: the file systems' mount tries, and everything that looks
       at A: in a row (the Garbage Bin, Computer), get the answer without the drive's slow checks */
    if (KeQueryTickCount() < x->EmptyUntil) return STATUS_NO_MEDIA_IN_DEVICE;
    ExAcquireFastMutex(&FdLock);
    NTSTATUS st = FdCheckChange(Dev) ? STATUS_SUCCESS : STATUS_NO_MEDIA_IN_DEVICE;
    if (st == STATUS_NO_MEDIA_IN_DEVICE) x->EmptyUntil = KeQueryTickCount() + 2000;
    while (n && NT_SUCCESS(st)) {
        ULONG cyl = lba / (x->SectorsPerTrack * x->Heads);
        ULONG head = (lba / x->SectorsPerTrack) % x->Heads;
        ULONG sec = lba % x->SectorsPerTrack + 1;
        ULONG count = MIN(n, x->SectorsPerTrack - sec + 1);
        if (Write) memcpy(FdBuffer, Buf, count * 512);
        st = FdTransfer(x, Write, cyl, head, sec, count);
        if (NT_SUCCESS(st) && !Write) memcpy(Buf, FdBuffer, count * 512);
        lba += count; n -= count; Buf += count * 512;
    }
    ExReleaseFastMutex(&FdLock);
    if (!NT_SUCCESS(st)) DbgPrint("floppy: %s of %c: failed (%08x)\n", Write ? "write" : "read", (CHAR)('A' + x->Drive), st);
    return st;
}

static NTSTATUS FdDispatch(PDEVICE_OBJECT Dev, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PFLOPPY_EXTENSION x = Dev->DeviceExtension;
    NTSTATUS st = STATUS_SUCCESS;
    ULONG_PTR info = 0;
    switch (sp->MajorFunction) {
    case IRP_MJ_READ:
    case IRP_MJ_WRITE:
        st = FdIo(Dev, sp->MajorFunction == IRP_MJ_WRITE, (ULONGLONG)sp->Parameters.Read.ByteOffset.QuadPart,
                  sp->Parameters.Read.Length, Irp->SystemBuffer);
        if (NT_SUCCESS(st)) info = sp->Parameters.Read.Length;
        break;
    case IRP_MJ_DEVICE_CONTROL:
        if (sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_STORAGE_CHECK_VERIFY) {
            /* the I/O manager asks before opening a file: a different disk drops the old one's files */
            if (KeQueryTickCount() < x->EmptyUntil) st = STATUS_NO_MEDIA_IN_DEVICE;
            else {
                ExAcquireFastMutex(&FdLock);
                st = FdCheckChange(Dev) ? STATUS_SUCCESS : STATUS_NO_MEDIA_IN_DEVICE;
                if (st == STATUS_NO_MEDIA_IN_DEVICE) x->EmptyUntil = KeQueryTickCount() + 2000;
                ExReleaseFastMutex(&FdLock);
            }
        } else if (sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_DISK_GET_LENGTH_INFO &&
            sp->Parameters.DeviceIoControl.OutputBufferLength >= 8) {
            *(PULONGLONG)Irp->UserBuffer = (ULONGLONG)x->Sectors * 512;
            info = 8;
        } else st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    case IRP_MJ_CREATE: case IRP_MJ_CLOSE: case IRP_MJ_CLEANUP: case IRP_MJ_FLUSH_BUFFERS:
        break;
    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
    }
    Irp->IoStatus.Status = st;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

static UCHAR FdCmos(UCHAR Reg)
{
    WRITE_PORT_UCHAR(0x70, Reg);
    return READ_PORT_UCHAR(0x71);
}

NTSTATUS FloppyDriverEntry(PDRIVER_OBJECT Drv, PUNICODE_STRING Reg)
{
    UNREFERENCED_PARAMETER(Reg);
    FdDriver = Drv;
    UCHAR types = FdCmos(0x10);
    if (!types) return STATUS_NO_SUCH_DEVICE;
    if (READ_PORT_UCHAR(FDC_MSR) == 0xFF) return STATUS_NO_SUCH_DEVICE;
    for (int i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) Drv->MajorFunction[i] = FdDispatch;
    FdBuffer = MmAllocateContiguousMemorySpecifyCache(18 * 512, 0, 0x00FFFFFF, 0x10000, MmCached);
    if (!FdBuffer) return STATUS_INSUFFICIENT_RESOURCES;
    FdBufferPhys = (ULONG)MmGetPhysicalAddress(FdBuffer);
    ExInitializeFastMutex(&FdLock);
    IoConnectInterrupt(NULL, FdIsr, NULL, 6);
    if (!FdReset()) { DbgPrint("floppy: the controller didn't answer\n"); return STATUS_NO_SUCH_DEVICE; }
    for (ULONG d = 0; d < 2; d++) {
        UCHAR t = d ? types & 0x0F : types >> 4;
        if (!t) continue;
        /* 1: 360K, 2: 1.2M, 3: 720K, 4: 1.44M, 5: 2.88M; ApexOS reads 1.44 MB (and 720 KB) disks */
        ULONG spt = t == 3 ? 9 : t == 5 ? 36 : t == 2 ? 15 : t == 1 ? 9 : 18;
        ULONG cyls = t == 1 ? 40 : 80;
        WCHAR name[32];
        _snwprintf(name, ARRAYSIZE(name), L"\\Device\\Floppy%u", d);
        PDEVICE_OBJECT dev;
        if (!NT_SUCCESS(IoCreateDevice(Drv, sizeof(FLOPPY_EXTENSION), name, FILE_DEVICE_DISK,
                                       FILE_REMOVABLE_MEDIA | FILE_FLOPPY_DISKETTE, FALSE, &dev))) continue;
        PFLOPPY_EXTENSION x = dev->DeviceExtension;
        memset(x, 0, sizeof(*x));
        x->Drive = d;
        x->SectorsPerTrack = spt;
        x->Heads = 2;
        x->Cylinders = cyls;
        x->Sectors = spt * 2 * cyls;
        x->Gap = 0x1B;
        x->Cylinder = -1;
        dev->SectorSize = 512;
        IoAllocateVpb(dev);
        _snprintf(dev->Description, sizeof(dev->Description), "Floppy disk drive %c: (%u KB)", (CHAR)('A' + d), x->Sectors / 2);
        IoAssignDriveLetter((WCHAR)('A' + d), name);
        IoFloppyDriveCount++;
        DbgPrint("floppy: drive %c: type %u, %u KB\n", (CHAR)('A' + d), t, x->Sectors / 2);
    }
    return IoFloppyDriveCount ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE;
}
