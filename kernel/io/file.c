/*
 * file.c - I/O manager file layer
 *
 * Opening "C:\Docs\a.txt":
 *   1. the DOS name becomes \GLOBAL??\C:\Docs\a.txt
 *   2. the object manager follows the symbolic link \GLOBAL??\C: ->
 *      \Device\HarddiskVolume1 and stops at the device, leaving \Docs\a.txt
 *   3. if no file system has mounted the volume yet, each registered file
 *      system is offered it (IRP_MN_MOUNT_VOLUME) until one accepts
 *   4. a FILE_OBJECT is created and IRP_MJ_CREATE goes to the file system's
 *      volume device, which fills in FsContext
 * Every later operation is an IRP to that volume device, as on NT.
 */
#include "../inc/apex.h"

POBJECT_TYPE IoFileObjectType;

#define IOP_MAX_FILE_SYSTEMS 8
static PDEVICE_OBJECT IopFileSystems[IOP_MAX_FILE_SYSTEMS];
static ULONG IopFileSystemCount;
static FAST_MUTEX IopMountLock;
static BOOLEAN IopMountLockReady;

NTSTATUS IoRegisterFileSystem(PDEVICE_OBJECT FsControlDevice)
{
    if (IopFileSystemCount >= IOP_MAX_FILE_SYSTEMS) return STATUS_INSUFFICIENT_RESOURCES;
    IopFileSystems[IopFileSystemCount++] = FsControlDevice;
    return STATUS_SUCCESS;
}

PVPB IoAllocateVpb(PDEVICE_OBJECT RealDevice)
{
    PVPB vpb = ExAllocatePoolZero(NonPagedPool, sizeof(VPB), ' bpV');
    if (vpb) {
        vpb->RealDevice = RealDevice;
        RealDevice->Vpb = vpb;
    }
    return vpb;
}

/* ------------------------------------------------------------ IRP helpers */
static PIRP IopBuildFileIrp(PDEVICE_OBJECT Target, UCHAR Major, UCHAR Minor, PFILE_OBJECT Fo,
                            PKEVENT Event, PIO_STATUS_BLOCK Iosb)
{
    PIRP irp = IoAllocateIrp(Target->StackSize ? Target->StackSize : 1);
    if (!irp) return NULL;
    KeInitializeEvent(Event, NotificationEvent, FALSE);
    irp->UserEvent = Event;
    irp->UserIosb = Iosb;
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = Major;
    sp->MinorFunction = Minor;
    sp->FileObject = Fo;
    return irp;
}

static NTSTATUS IopSendIrp(PDEVICE_OBJECT Target, PIRP Irp, PKEVENT Event, PIO_STATUS_BLOCK Iosb,
                           PULONG_PTR Information)
{
    NTSTATUS st = IoCallDriver(Target, Irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, NULL);
        st = Iosb->Status;
    } else {
        st = Irp->IoStatus.Status;
    }
    if (Information) *Information = Irp->IoStatus.Information;
    IoFreeIrp(Irp);
    return st;
}

static PDEVICE_OBJECT IopTarget(PFILE_OBJECT Fo)
{
    return Fo->RawDevice ? Fo->DeviceObject : Fo->Vpb->DeviceObject;
}

NTSTATUS IoReadWriteDevice(PDEVICE_OBJECT Device, BOOLEAN Write, ULONGLONG Offset, PVOID Buffer, ULONG Length)
{
    KEVENT ev;
    IO_STATUS_BLOCK iosb = { 0, 0 };
    LARGE_INTEGER off;
    off.QuadPart = (LONGLONG)Offset;
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    PIRP irp = IoBuildSynchronousFsdRequest(Write ? IRP_MJ_WRITE : IRP_MJ_READ, Device, Buffer, Length,
                                            &off, &ev, &iosb);
    if (!irp) return STATUS_INSUFFICIENT_RESOURCES;
    return IopSendIrp(Device, irp, &ev, &iosb, NULL);
}

/* ------------------------------------------------------------ mounting */
NTSTATUS IoVerifyVolume(PDEVICE_OBJECT RealDevice)
{
    PVPB vpb = RealDevice->Vpb;
    if (!vpb) return STATUS_INVALID_DEVICE_REQUEST;
    if (vpb->Flags & VPB_MOUNTED) return STATUS_SUCCESS;
    if (IopMountLockReady) ExAcquireFastMutex(&IopMountLock);
    NTSTATUS st = STATUS_UNRECOGNIZED_VOLUME;
    if (!(vpb->Flags & VPB_MOUNTED)) {
        ULONG want = RealDevice->DeviceType == FILE_DEVICE_CD_ROM && !(RealDevice->Characteristics & FILE_DISK_FS_MEDIA)
                         ? FILE_DEVICE_CD_ROM_FILE_SYSTEM : FILE_DEVICE_DISK_FILE_SYSTEM;
        /* a floppy drive: one look for a disk first, rather than each file system finding it empty */
        if (RealDevice->Characteristics & FILE_FLOPPY_DISKETTE) {
            UCHAR probe[512];
            if (CcReadDevice(RealDevice, 0, probe, sizeof(probe)) == STATUS_NO_MEDIA_IN_DEVICE) {
                if (IopMountLockReady) ExReleaseFastMutex(&IopMountLock);
                return STATUS_NO_MEDIA_IN_DEVICE;
            }
        }
        for (ULONG i = 0; i < IopFileSystemCount && st != STATUS_SUCCESS && st != STATUS_NO_MEDIA_IN_DEVICE; i++) {
            PDEVICE_OBJECT fs = IopFileSystems[i];
            if (fs->DeviceType != want) continue;
            KEVENT ev;
            IO_STATUS_BLOCK iosb = { 0, 0 };
            PIRP irp = IopBuildFileIrp(fs, IRP_MJ_FILE_SYSTEM_CONTROL, IRP_MN_MOUNT_VOLUME, NULL, &ev, &iosb);
            if (!irp) { st = STATUS_INSUFFICIENT_RESOURCES; break; }
            PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
            sp->Parameters.MountVolume.Vpb = vpb;
            sp->Parameters.MountVolume.DeviceObject = RealDevice;
            NTSTATUS r = IopSendIrp(fs, irp, &ev, &iosb, NULL);
            if (NT_SUCCESS(r) && (vpb->Flags & VPB_MOUNTED)) {
                st = STATUS_SUCCESS;
                DbgPrint("Io: %s mounted %s\n", fs->DriverObject->Description, RealDevice->Description);
            } else if (r == STATUS_NO_MEDIA_IN_DEVICE) {
                st = r;
            }
        }
    } else {
        st = STATUS_SUCCESS;
    }
    if (IopMountLockReady) ExReleaseFastMutex(&IopMountLock);
    return st;
}

/* CD and floppy drives: was the disc changed since we last looked? The drive is asked at most every quarter
   second; a new disc drops the mounted file system and the cached sectors (IoMediaChanged) */
static VOID IopCheckDisc(PDEVICE_OBJECT Dev)
{
    static PDEVICE_OBJECT seen[4];
    static ULONGLONG when[4];
    ULONG k = 0;
    while (k < 4 && seen[k] && seen[k] != Dev) k++;
    if (k == 4) k = 0;
    ULONGLONG now = KeQueryTickCount();
    if (seen[k] == Dev && now - when[k] < 250) return;
    seen[k] = Dev;
    when[k] = now;
    IoSyncDeviceControl(Dev, IOCTL_STORAGE_CHECK_VERIFY, NULL, 0, NULL, 0, NULL);
}

/* ------------------------------------------------------------ file objects */
static VOID IopDeleteFile(PVOID Object)
{
    PFILE_OBJECT fo = Object;
    if (fo->FsContext || fo->RawDevice) {
        PDEVICE_OBJECT target = IopTarget(fo);
        if (target) {
            for (int pass = 0; pass < 2; pass++) {
                KEVENT ev;
                IO_STATUS_BLOCK iosb = { 0, 0 };
                PIRP irp = IopBuildFileIrp(target, pass ? IRP_MJ_CLOSE : IRP_MJ_CLEANUP, 0, fo, &ev, &iosb);
                if (irp) IopSendIrp(target, irp, &ev, &iosb, NULL);
            }
        }
    }
    if (fo->DeviceObject) ObDereferenceObject(fo->DeviceObject);
}

/* "C:\x", "c:/x", "\Device\..." -> NT path */
static NTSTATUS IopNormalizePath(PCWSTR In, PWCHAR Out, ULONG OutChars)
{
    ULONG n = 0;
    if (((In[0] >= 'A' && In[0] <= 'Z') || (In[0] >= 'a' && In[0] <= 'z')) && In[1] == ':') {
        static const WCHAR prefix[] = L"\\GLOBAL??\\";
        for (ULONG i = 0; prefix[i]; i++) Out[n++] = prefix[i];
        Out[n++] = RtlUpcaseUnicodeChar(In[0]);
        Out[n++] = ':';
        In += 2;
        if (*In != '\\' && *In != '/') Out[n++] = '\\';
    }
    for (; *In; In++) {
        if (n + 1 >= OutChars) return STATUS_OBJECT_NAME_INVALID;
        WCHAR c = *In == '/' ? '\\' : *In;
        if (c == '\\' && n && Out[n - 1] == '\\') continue;      /* collapse "\\" */
        Out[n++] = c;
    }
    if (n > 1 && Out[n - 1] == '\\' && Out[n - 2] != ':') n--;   /* strip trailing "\" except "C:\" */
    Out[n] = 0;
    return STATUS_SUCCESS;
}

NTSTATUS IoCreateFileObject(PCWSTR Path, ULONG Disposition, ULONG Options, ULONG Attributes,
                            PFILE_OBJECT *FileObject, PULONG_PTR Information)
{
    WCHAR full[300], rem[260];
    if (!Path || !Path[0]) return STATUS_OBJECT_NAME_INVALID;       /* no file named: not a page fault */
    NTSTATUS st = IopNormalizePath(Path, full, ARRAYSIZE(full));
    if (!NT_SUCCESS(st)) return st;
    PVOID obj;
    st = ObReferenceObjectByPath(full, &obj, rem, ARRAYSIZE(rem));
    if (!NT_SUCCESS(st)) return st == STATUS_OBJECT_NAME_NOT_FOUND ? STATUS_OBJECT_PATH_NOT_FOUND : st;
    if (ObGetObjectType(obj) != IoDeviceObjectType) {
        ObDereferenceObject(obj);
        return STATUS_OBJECT_TYPE_MISMATCH;
    }
    PDEVICE_OBJECT dev = obj;
    BOOLEAN emptyRem = rem[0] == 0 || (rem[0] == '\\' && rem[1] == 0);

    PFILE_OBJECT fo;
    st = ObCreateObject(IoFileObjectType, NULL, sizeof(FILE_OBJECT), (PVOID *)&fo);
    if (!NT_SUCCESS(st)) { ObDereferenceObject(dev); return st; }
    memset(fo, 0, sizeof(*fo));
    fo->DeviceObject = dev;                   /* owns the reference from the lookup */

    if ((Options & FILE_OPEN_RAW_DEVICE) || !dev->Vpb) {
        if (!emptyRem) { ObDereferenceObject(fo); return STATUS_OBJECT_PATH_NOT_FOUND; }
        fo->RawDevice = TRUE;
        if (Information) *Information = FILE_OPENED;
        *FileObject = fo;
        return STATUS_SUCCESS;
    }

    if (dev->DeviceType == FILE_DEVICE_CD_ROM || (dev->Characteristics & FILE_FLOPPY_DISKETTE)) IopCheckDisc(dev);   /* a different disc or floppy: mount it afresh */
    st = IoVerifyVolume(dev);
    if (!NT_SUCCESS(st)) { ObDereferenceObject(fo); return st; }
    fo->Vpb = dev->Vpb;
    PCWSTR name = emptyRem ? L"\\" : rem;
    SIZE_T len = wcslen(name);
    memcpy(fo->FileNameBuffer, name, (len + 1) * 2);
    RtlInitUnicodeString(&fo->FileName, fo->FileNameBuffer);

    KEVENT ev;
    IO_STATUS_BLOCK iosb = { 0, 0 };
    PDEVICE_OBJECT target = fo->Vpb->DeviceObject;
    if (!target || !target->DriverObject) {
        DbgPrint("Io: %S: the volume has no file system device (vpb flags %x, %p)\n", full, fo->Vpb->Flags, target);
        ObDereferenceObject(fo);
        return STATUS_UNRECOGNIZED_VOLUME;
    }
    PIRP irp = IopBuildFileIrp(target, IRP_MJ_CREATE, 0, fo, &ev, &iosb);
    if (!irp) { ObDereferenceObject(fo); return STATUS_INSUFFICIENT_RESOURCES; }
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    sp->Parameters.Create.Options = (Disposition << 24) | (Options & 0x00FFFFFF);
    sp->Parameters.Create.FileAttributes = Attributes;
    ULONG_PTR info = 0;
    st = IopSendIrp(target, irp, &ev, &iosb, &info);
    if (!NT_SUCCESS(st)) {
        fo->FsContext = NULL;
        ObDereferenceObject(fo);
        return st;
    }
    if (Information) *Information = info;
    *FileObject = fo;
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------ Zw API */
NTSTATUS ZwCreateFile(PHANDLE FileHandle, PCWSTR Path, ULONG Disposition, ULONG Options,
                      ULONG Attributes, PIO_STATUS_BLOCK IoStatus)
{
    PFILE_OBJECT fo;
    ULONG_PTR info = 0;
    NTSTATUS st = IoCreateFileObject(Path, Disposition, Options, Attributes, &fo, &info);
    if (IoStatus) { IoStatus->Status = st; IoStatus->Information = info; }
    if (!NT_SUCCESS(st)) return st;
    st = ObInsertHandle(fo, FileHandle);
    if (!NT_SUCCESS(st)) ObDereferenceObject(fo);
    return st;
}

NTSTATUS ZwOpenFile(PHANDLE FileHandle, PCWSTR Path, ULONG Options)
{
    return ZwCreateFile(FileHandle, Path, FILE_OPEN, Options, 0, NULL);
}

static NTSTATUS IopReadWrite(HANDLE h, BOOLEAN Write, PVOID Buffer, ULONG Length,
                             PLARGE_INTEGER ByteOffset, PULONG Transferred)
{
    PFILE_OBJECT fo;
    if (Transferred) *Transferred = 0;
    NTSTATUS st = ObReferenceObjectByHandle(h, IoFileObjectType, (PVOID *)&fo);
    if (!NT_SUCCESS(st)) return st;
    LARGE_INTEGER off = ByteOffset ? *ByteOffset : fo->CurrentByteOffset;
    PDEVICE_OBJECT target = IopTarget(fo);
    KEVENT ev;
    IO_STATUS_BLOCK iosb = { 0, 0 };
    PIRP irp = IopBuildFileIrp(target, Write ? IRP_MJ_WRITE : IRP_MJ_READ, 0, fo, &ev, &iosb);
    if (!irp) { ObDereferenceObject(fo); return STATUS_INSUFFICIENT_RESOURCES; }
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    sp->Parameters.Read.Length = Length;
    sp->Parameters.Read.ByteOffset = off;
    irp->SystemBuffer = Buffer;
    irp->UserBuffer = Buffer;
    ULONG_PTR info = 0;
    st = IopSendIrp(target, irp, &ev, &iosb, &info);
    if (NT_SUCCESS(st)) {
        fo->CurrentByteOffset.QuadPart = off.QuadPart + info;
        if (Transferred) *Transferred = (ULONG)info;
    }
    ObDereferenceObject(fo);
    return st;
}

NTSTATUS ZwReadFile(HANDLE h, PVOID Buffer, ULONG Length, PLARGE_INTEGER ByteOffset, PULONG BytesRead)
{
    return IopReadWrite(h, FALSE, Buffer, Length, ByteOffset, BytesRead);
}

NTSTATUS ZwWriteFile(HANDLE h, PVOID Buffer, ULONG Length, PLARGE_INTEGER ByteOffset, PULONG BytesWritten)
{
    return IopReadWrite(h, TRUE, Buffer, Length, ByteOffset, BytesWritten);
}

static NTSTATUS IopInfoCall(HANDLE h, UCHAR Major, UCHAR Minor, ULONG Class, PVOID Buffer, ULONG Length,
                            BOOLEAN Restart, BOOLEAN Single, PULONG Returned)
{
    PFILE_OBJECT fo;
    NTSTATUS st = ObReferenceObjectByHandle(h, IoFileObjectType, (PVOID *)&fo);
    if (!NT_SUCCESS(st)) return st;
    if (fo->RawDevice && Major != IRP_MJ_FLUSH_BUFFERS) { ObDereferenceObject(fo); return STATUS_INVALID_DEVICE_REQUEST; }
    PDEVICE_OBJECT target = IopTarget(fo);
    KEVENT ev;
    IO_STATUS_BLOCK iosb = { 0, 0 };
    PIRP irp = IopBuildFileIrp(target, Major, Minor, fo, &ev, &iosb);
    if (!irp) { ObDereferenceObject(fo); return STATUS_INSUFFICIENT_RESOURCES; }
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    switch (Major) {
    case IRP_MJ_DIRECTORY_CONTROL:
        sp->Parameters.QueryDirectory.Length = Length;
        sp->Parameters.QueryDirectory.FileInformationClass = Class;
        sp->Parameters.QueryDirectory.RestartScan = Restart;
        sp->Parameters.QueryDirectory.ReturnSingleEntry = Single;
        break;
    case IRP_MJ_QUERY_INFORMATION:
    case IRP_MJ_SET_INFORMATION:
        sp->Parameters.QueryFile.Length = Length;
        sp->Parameters.QueryFile.FileInformationClass = Class;
        break;
    case IRP_MJ_QUERY_VOLUME_INFORMATION:
        sp->Parameters.QueryVolume.Length = Length;
        sp->Parameters.QueryVolume.FsInformationClass = Class;
        break;
    }
    irp->SystemBuffer = Buffer;
    irp->UserBuffer = Buffer;
    ULONG_PTR info = 0;
    st = IopSendIrp(target, irp, &ev, &iosb, &info);
    if (Returned) *Returned = (ULONG)info;
    ObDereferenceObject(fo);
    return st;
}

NTSTATUS ZwQueryDirectoryFile(HANDLE h, PVOID Buffer, ULONG Length, BOOLEAN ReturnSingleEntry,
                              BOOLEAN RestartScan, PULONG BytesReturned)
{
    return IopInfoCall(h, IRP_MJ_DIRECTORY_CONTROL, IRP_MN_QUERY_DIRECTORY, FileDirectoryInformation,
                       Buffer, Length, RestartScan, ReturnSingleEntry, BytesReturned);
}

NTSTATUS ZwQueryInformationFile(HANDLE h, PVOID Info, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    if (Class == FilePositionInformation) {           /* handled by the I/O manager, as on NT */
        PFILE_OBJECT fo;
        NTSTATUS st = ObReferenceObjectByHandle(h, IoFileObjectType, (PVOID *)&fo);
        if (!NT_SUCCESS(st)) return st;
        ((FILE_POSITION_INFORMATION *)Info)->CurrentByteOffset = fo->CurrentByteOffset;
        ObDereferenceObject(fo);
        return STATUS_SUCCESS;
    }
    return IopInfoCall(h, IRP_MJ_QUERY_INFORMATION, 0, Class, Info, Length, FALSE, FALSE, NULL);
}

NTSTATUS ZwSetInformationFile(HANDLE h, PVOID Info, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    if (Class == FilePositionInformation) {
        PFILE_OBJECT fo;
        NTSTATUS st = ObReferenceObjectByHandle(h, IoFileObjectType, (PVOID *)&fo);
        if (!NT_SUCCESS(st)) return st;
        fo->CurrentByteOffset = ((FILE_POSITION_INFORMATION *)Info)->CurrentByteOffset;
        ObDereferenceObject(fo);
        return STATUS_SUCCESS;
    }
    return IopInfoCall(h, IRP_MJ_SET_INFORMATION, 0, Class, Info, Length, FALSE, FALSE, NULL);
}

NTSTATUS ZwQueryVolumeInformationFile(HANDLE h, PVOID Info, ULONG Length, FS_INFORMATION_CLASS Class)
{
    return IopInfoCall(h, IRP_MJ_QUERY_VOLUME_INFORMATION, 0, Class, Info, Length, FALSE, FALSE, NULL);
}

NTSTATUS ZwFlushBuffersFile(HANDLE h)
{
    return IopInfoCall(h, IRP_MJ_FLUSH_BUFFERS, 0, 0, NULL, 0, FALSE, FALSE, NULL);
}

NTSTATUS ZwDeleteFile(PCWSTR Path)
{
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Path, 0);
    if (!NT_SUCCESS(st)) return st;
    FILE_DISPOSITION_INFORMATION d = { TRUE };
    st = ZwSetInformationFile(h, &d, sizeof(d), FileDispositionInformation);
    ZwClose(h);
    return st;
}

NTSTATUS IoReadWholeFile(PCWSTR Path, PVOID *Buffer, PULONG Size)
{
    HANDLE h;
    *Buffer = NULL;
    *Size = 0;
    NTSTATUS st = ZwOpenFile(&h, Path, FILE_NON_DIRECTORY_FILE);
    if (!NT_SUCCESS(st)) return st;
    FILE_STANDARD_INFORMATION si;
    st = ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation);
    if (NT_SUCCESS(st)) {
        ULONG n = (ULONG)si.EndOfFile.QuadPart;
        PVOID buf = ExAllocatePoolWithTag(NonPagedPool, n ? n : 1, 'eliF');
        if (!buf) st = STATUS_INSUFFICIENT_RESOURCES;
        else {
            ULONG got = 0;
            LARGE_INTEGER zero = { .QuadPart = 0 };
            st = n ? ZwReadFile(h, buf, n, &zero, &got) : STATUS_SUCCESS;
            if (NT_SUCCESS(st)) { *Buffer = buf; *Size = got; }
            else ExFreePool(buf);
        }
    }
    ZwClose(h);
    return st;
}

NTSTATUS IoWriteWholeFile(PCWSTR Path, PVOID Buffer, ULONG Size)
{
    HANDLE h;
    NTSTATUS st = ZwCreateFile(&h, Path, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (!NT_SUCCESS(st)) return st;
    ULONG done = 0;
    LARGE_INTEGER zero = { .QuadPart = 0 };
    if (Size) st = ZwWriteFile(h, Buffer, Size, &zero, &done);
    if (NT_SUCCESS(st) && done != Size) st = STATUS_DISK_FULL;
    ZwClose(h);
    return st;
}

/* ------------------------------------------------------------ drive letters */
ULONG IoDriveGeneration;

WCHAR IoFreeDriveLetter(WCHAR From)
{
    for (WCHAR l = From; l <= 'Z'; l++) if (IoQueryDriveKind(l) == DRIVE_KIND_NONE) return l;
    return 0;
}

VOID IoFindVolumeOnMedia(PUCHAR S, ULONGLONG Total, PULONGLONG Start, PULONGLONG Count)
{
    *Start = 0;
    *Count = Total;
    if (S[510] != 0x55 || S[511] != 0xAA) return;
    USHORT bps = S[11] | (S[12] << 8);
    UCHAR spc = S[13];
    BOOLEAN bpb = (S[0] == 0xEB || S[0] == 0xE9) && (bps == 512 || bps == 1024 || bps == 2048 || bps == 4096) &&
                  spc && !(spc & (spc - 1)) && (S[21] == 0xF0 || S[21] >= 0xF8);
    if (bpb) return;                                        /* a boot sector: the whole medium is the volume */
    for (ULONG p = 0; p < 4; p++) {
        PUCHAR e = S + 446 + p * 16;
        ULONG st = e[8] | (e[9] << 8) | (e[10] << 16) | ((ULONG)e[11] << 24);
        ULONG n = e[12] | (e[13] << 8) | (e[14] << 16) | ((ULONG)e[15] << 24);
        UCHAR t = e[4];
        if (!t || t == 0x05 || t == 0x0F || t == 0x85 || t == 0xEE || !n || st + (ULONGLONG)n > Total) continue;
        *Start = st;
        *Count = n;
        return;
    }
}

/* ------------------------------------------------------------ partition tables (Milestone 23)
   MBR: the four primary entries, and the logical drives in an extended partition's chain.
   GPT (a protective 0xEE entry in the MBR): the entries of the header at sector 1; basic data
   (Windows) and Linux file system partitions, not the EFI system, reserved or recovery ones. */
static const UCHAR GuidBasicData[16] = { 0xA2,0xA0,0xD0,0xEB, 0xE5,0xB9, 0x33,0x44, 0x87,0xC0, 0x68,0xB6,0xB7,0x26,0x99,0xC7 };
static const UCHAR GuidLinuxData[16] = { 0xAF,0x3D,0xC6,0x0F, 0x83,0x84, 0x72,0x47, 0x8E,0x79, 0x3D,0x69,0xD8,0x47,0x7D,0xE4 };

static BOOLEAN IopIsBootSector(const UCHAR *S)
{
    USHORT bps = S[11] | (S[12] << 8);
    UCHAR spc = S[13];
    if (!memcmp(S + 3, "EXFAT   ", 8) || !memcmp(S + 3, "NTFS    ", 8)) return TRUE;
    return (S[0] == 0xEB || S[0] == 0xE9) && (bps == 512 || bps == 1024 || bps == 2048 || bps == 4096) &&
           spc && !(spc & (spc - 1)) && (S[21] == 0xF0 || S[21] >= 0xF8);
}

static BOOLEAN IopMbrData(UCHAR t) { return t && t != 0x05 && t != 0x0F && t != 0x85 && t != 0xEE && t != 0xEF; }

ULONG IoReadPartitions(IO_READ_SECTORS Read, PVOID Ctx, ULONGLONG Total, IO_PARTITION *Out, ULONG Max, PBOOLEAN Gpt)
{
    UCHAR *s = ExAllocatePoolWithTag(NonPagedPool, 2048, 'trPI');
    ULONG n = 0;
    if (Gpt) *Gpt = FALSE;
    if (!s) return 0;
    if (!NT_SUCCESS(Read(Ctx, 0, 1, s)) || s[510] != 0x55 || s[511] != 0xAA || IopIsBootSector(s)) goto out;
    BOOLEAN protective = FALSE;
    for (ULONG p = 0; p < 4; p++) if (s[446 + p * 16 + 4] == 0xEE) protective = TRUE;
    if (protective && NT_SUCCESS(Read(Ctx, 1, 1, s + 512)) && !memcmp(s + 512, "EFI PART", 8)) {
        PUCHAR h = s + 512;
        ULONGLONG entLba = *(ULONGLONG *)(h + 72);
        ULONG count = *(PULONG)(h + 80), size = *(PULONG)(h + 84);
        if (Gpt) *Gpt = TRUE;
        if (size < 128 || size > 512 || count > 256) goto out;
        for (ULONG i = 0; i < count && n < Max; i++) {
            ULONGLONG byte = (ULONGLONG)i * size;
            if (!NT_SUCCESS(Read(Ctx, entLba + byte / 512, 1, s + 1024))) break;
            PUCHAR e = s + 1024 + byte % 512;
            BOOLEAN data = !memcmp(e, GuidBasicData, 16), isLinux = !memcmp(e, GuidLinuxData, 16);
            ULONGLONG first = *(ULONGLONG *)(e + 32), last = *(ULONGLONG *)(e + 40);
            if ((!data && !isLinux) || !first || last < first || last >= Total) continue;
            ULONGLONG attrs = *(ULONGLONG *)(e + 48);
            if (attrs & (1ull << 62)) continue;                  /* hidden */
            IO_PARTITION *o = &Out[n++];
            memset(o, 0, sizeof(*o));
            o->Start = first;
            o->Count = last - first + 1;
            o->Slot = i + 1;
            o->Type = isLinux ? 0x83 : 0x07;
            o->Gpt = TRUE;
        }
        goto out;
    }
    UCHAR mbr[64];
    memcpy(mbr, s + 446, 64);
    ULONGLONG ext = 0;
    for (ULONG p = 0; p < 4; p++) {
        PUCHAR e = mbr + p * 16;
        ULONG st = *(PULONG)(e + 8), cnt = *(PULONG)(e + 12);
        if ((e[4] == 0x05 || e[4] == 0x0F || e[4] == 0x85) && cnt) { if (!ext) ext = st; continue; }
        /* an EFI system partition counts here (Milestone 38: Setup's System Reserved, which atapi.c keeps
           without a letter); removable media skip it (IoFindVolumeOnMediaEx) */
        if ((!IopMbrData(e[4]) && e[4] != 0xEF) || !cnt || st + (ULONGLONG)cnt > Total || n >= Max) continue;
        IO_PARTITION *o = &Out[n++];
        memset(o, 0, sizeof(*o));
        o->Start = st; o->Count = cnt; o->Slot = p + 1; o->Type = e[4]; o->Active = e[0] == 0x80;
    }
    /* the logical drives: each EBR has one, and a link to the next EBR (relative to the extended partition) */
    ULONGLONG ebr = ext;
    for (ULONG slot = 5, guard = 0; ext && guard < 64 && n < Max; guard++) {
        if (!NT_SUCCESS(Read(Ctx, ebr, 1, s)) || s[510] != 0x55 || s[511] != 0xAA) break;
        PUCHAR e = s + 446, l = s + 462;
        ULONG st = *(PULONG)(e + 8), cnt = *(PULONG)(e + 12);
        if (IopMbrData(e[4]) && cnt && ebr + st + cnt <= Total) {
            IO_PARTITION *o = &Out[n++];
            memset(o, 0, sizeof(*o));
            o->Start = ebr + st; o->Count = cnt; o->Slot = slot++; o->Type = e[4];
        }
        ULONG next = *(PULONG)(l + 8);
        if (!(l[4] == 0x05 || l[4] == 0x0F || l[4] == 0x85) || !next) break;
        ebr = ext + next;
    }
out:
    ExFreePool(s);
    return n;
}

VOID IoFindVolumeOnMediaEx(IO_READ_SECTORS Read, PVOID Ctx, ULONGLONG Total, PULONGLONG Start, PULONGLONG Count)
{
    IO_PARTITION p[4];
    *Start = 0;
    *Count = Total;
    ULONG n = IoReadPartitions(Read, Ctx, Total, p, 4, NULL);
    for (ULONG i = 0; i < n; i++)
        if (p[i].Type != 0xEF || i + 1 == n) { *Start = p[i].Start; *Count = p[i].Count; break; }
}

VOID IoMediaChanged(PDEVICE_OBJECT Device)
{
    CcPurgeDevice(Device);
    if (Device->Vpb && (Device->Vpb->Flags & VPB_MOUNTED)) Device->Vpb->Flags &= ~VPB_MOUNTED;
}

NTSTATUS IoAssignDriveLetter(WCHAR Letter, PCWSTR DeviceName)
{
    IoDriveGeneration++;
    WCHAR link[] = L"\\GLOBAL??\\X:";
    link[10] = Letter;
    ObDeleteObjectName(link);
    NTSTATUS st = ObCreateSymbolicLink(link, DeviceName);
    if (NT_SUCCESS(st)) DbgPrint("Io: %c: -> %S\n", (CHAR)Letter, DeviceName);
    return st;
}

ULONG IoQueryDriveKind(WCHAR Letter)
{
    WCHAR link[] = L"\\GLOBAL??\\X:", rem[8];
    link[10] = Letter;
    PVOID obj;
    if (!NT_SUCCESS(ObReferenceObjectByPath(link, &obj, rem, ARRAYSIZE(rem)))) return DRIVE_KIND_NONE;
    ULONG kind = DRIVE_KIND_NONE;
    if (ObGetObjectType(obj) == IoDeviceObjectType) {
        PDEVICE_OBJECT d = obj;
        kind = d->DeviceType == FILE_DEVICE_CD_ROM ? DRIVE_KIND_CDROM
             : (d->Characteristics & FILE_REMOTE_DEVICE) ? DRIVE_KIND_SHARED
             : (d->Characteristics & FILE_FLOPPY_DISKETTE) ? DRIVE_KIND_FLOPPY
             : (d->Characteristics & FILE_REMOVABLE_MEDIA) ? DRIVE_KIND_REMOVABLE : DRIVE_KIND_FIXED;
    }
    ObDereferenceObject(obj);
    return kind;
}

NTSTATUS IoDeleteDriveLetter(WCHAR Letter)
{
    WCHAR link[] = L"\\GLOBAL??\\X:";
    link[10] = Letter;
    IoDriveGeneration++;
    return ObDeleteObjectName(link);
}

VOID IopInitializeFileSystemSupport(VOID)
{
    ObCreateObjectType(L"File", IopDeleteFile, &IoFileObjectType);
    IoDeviceObjectType->ParseStop = TRUE;
    ExInitializeFastMutex(&IopMountLock);
    IopMountLockReady = TRUE;
}

/* ------------------------------------------------------------ volume control (Milestone 38)
   File-system requests that aren't about one file: CHKDSK, and the volume's "dirty" flag (set
   while it's mounted and changing, cleared by a proper shutdown), to find a C: that wasn't shut
   down properly. They go to the file system that has the file's volume mounted. */
NTSTATUS ZwFsControlFile(HANDLE h, ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    PFILE_OBJECT fo;
    NTSTATUS st = ObReferenceObjectByHandle(h, IoFileObjectType, (PVOID *)&fo);
    if (!NT_SUCCESS(st)) return st;
    if (fo->RawDevice) { ObDereferenceObject(fo); return STATUS_INVALID_DEVICE_REQUEST; }
    PDEVICE_OBJECT target = IopTarget(fo);
    KEVENT ev;
    IO_STATUS_BLOCK iosb = { 0, 0 };
    PIRP irp = IopBuildFileIrp(target, IRP_MJ_FILE_SYSTEM_CONTROL, IRP_MN_USER_FS_REQUEST, fo, &ev, &iosb);
    if (!irp) { ObDereferenceObject(fo); return STATUS_INSUFFICIENT_RESOURCES; }
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    sp->Parameters.FileSystemControl.FsControlCode = Code;
    sp->Parameters.FileSystemControl.InputBufferLength = InLength;
    sp->Parameters.FileSystemControl.OutputBufferLength = OutLength;
    sp->Parameters.FileSystemControl.InputBuffer = In;
    irp->SystemBuffer = Out ? Out : In;
    irp->UserBuffer = Out;
    ULONG_PTR info = 0;
    st = IopSendIrp(target, irp, &ev, &iosb, &info);
    ObDereferenceObject(fo);
    return st;
}

static NTSTATUS IopVolumeControl(WCHAR Letter, ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    WCHAR root[4] = { Letter, L':', L'\\', 0 };
    HANDLE h;
    NTSTATUS st = ZwCreateFile(&h, root, FILE_OPEN, FILE_DIRECTORY_FILE, 0, NULL);
    if (!NT_SUCCESS(st)) return st;
    st = ZwFsControlFile(h, Code, In, InLength, Out, OutLength);
    ZwClose(h);
    return st;
}

NTSTATUS IoCheckVolume(WCHAR Letter, IO_CHECK_RESULT *Result)
{
    BOOLEAN fix = Result->Fix;
    volatile ULONG *pm = Result->Permille;
    memset(Result, 0, sizeof(*Result));
    Result->Fix = fix;
    Result->Permille = pm;
    return IopVolumeControl(Letter, FSCTL_APEX_CHECK_VOLUME, Result, sizeof(*Result), Result, sizeof(*Result));
}

BOOLEAN IoVolumeWasDirty(WCHAR Letter)
{
    if (KeHasBootOption("/NODIRTYBIT")) return FALSE;
    BOOLEAN dirty = FALSE;
    if (!NT_SUCCESS(IopVolumeControl(Letter, FSCTL_APEX_IS_DIRTY, NULL, 0, &dirty, sizeof(dirty)))) return FALSE;
    return dirty;
}

/* shutting down or restarting: every volume marked clean, the NVMe drives told (they lose
   what's in their caches if the power goes without it) */
VOID IoShutdownSystem(VOID)
{
    ULONG n = 0;
    for (WCHAR l = 'A'; l <= 'Z'; l++) {
        if (!IoQueryDriveKind(l)) continue;
        if (NT_SUCCESS(IopVolumeControl(l, FSCTL_APEX_MARK_CLEAN, NULL, 0, NULL, 0))) n++;
    }
    DbgPrint("Io: shutdown: %u volume(s) marked clean\n", n);
    NvmeShutdown();
}
