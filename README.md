# ApexOS — Milestone 40

A small graphical operating system with an NT-style kernel, written from scratch in C and
assembly. It runs from its installation disc or installs onto the hard disk of a VirtualBox
virtual machine, and starts to a Frutiger Aero desktop.

Each milestone has its own ISO, so you can test them separately:

| ISO | Adds |
|---|---|
| `ApexOS-M1.iso` | Boot manager, kernel, display, keyboard, mouse, sound, desktop |
| `ApexOS-M2.iso` | IDE disk and CD driver, FAT32 and CD file systems, the Computer window, boot menu |
| `ApexOS-M3.iso` | Window manager (resize, maximize, Aero Snap, right-click menus, Alt+Tab) and the five Aero themes |
| `ApexOS-M4-Notepad.iso` | Milestone 4, part 1: Notepad, Open/Save dialogs, message boxes, the clipboard |
| `ApexOS-M4.iso` | All of Milestone 4: Notepad, the Command Prompt and Minesweeper |
| `ApexOS-M5.iso` | Setup (installs ApexOS on the hard disk), F8 Advanced Boot Options, animated boot and shutdown screens, test features removed |
| `ApexOS-<Edition>-<arch>.iso` (M40) | **Milestone 40**: your own picture or colour behind the Fluent, Metro and Metro 2015 login and lock screens |
| `ApexOS-<Edition>-<arch>.iso` (M39) | **Milestone 39**: ApexOS Student and ApexOS Educator for schools, with Classroom to watch and run a computer lab |
| `ApexOS-<Edition>-<arch>.iso` (M38) | **Milestone 38**: starting on UEFI PCs (64-bit and 32-bit firmware, Secure Boot through shim), Rufus ISO-mode USB drives under BIOS and UEFI, the speech engine as SPEECH.DLL with SAPI 4 and 5 for Windows programs, game controllers, printing, Apex Firewall, ext4 drives (read-only), **Thundershock Options**, new sound schemes with their own startup sounds (Fluent is the default), FAT32, exFAT or NTFS in Setup, and a quicker Apex Internal PC |
| `ApexOS-<Edition>-<arch>.iso` (M37) | **Milestone 37**: Ease of Access: Narrator (Flite voices), Magnifier, high contrast and colour filters, the On-Screen Keyboard, display scaling to 300% |
| `ApexOS-<Edition>-<arch>.iso` (M36) | **Milestone 36**: time zones and internet time, virtual desktops with Task View (Win+Tab) and hot corners, Apex Search (Alt+Space, Win+S) and Quick Look, Command Prompt tabs, processor power management |
| `ApexOS-<Edition>-<arch>.iso` (M35) | **Milestone 35**: ready for real PCs: ACPI (ACPICA) with batteries, lid and brightness, Intel and Realtek Ethernet, firmware display modes and EDID, smoother animations |
| `ApexOS-<Edition>-<arch>.iso` (M34) | **Milestone 34**: Apex Internal PC, virtual PCs like Windows Virtual PC (a Bochs port) |
| `ApexOS-<Edition>-<arch>.iso` (M33) | **Milestone 33**: ApexZIP and compressed folders, Thundershock 3.1 (fetch, XMLHttpRequest, cookies) |
| `ApexOS-<Edition>-<arch>.iso` (M32) | **Milestone 32**: Apex Live (Film Editor, Family Controls, Chat, Live Toolbar, Journal Writer, Live Slideshow), redrawn boot and logon screens |
| `ApexOS-<Edition>-<arch>.iso` (M31) | **Milestone 31**: the modern web for Thundershock: QuickJS (ES2023), TLS 1.3, gzip, WebP and SVG, :hover, sticky boxes, gradients |
| `ApexOS-<Edition>-<arch>.iso` (M30) | **Milestone 30**: ApexOS Starter and Apex Thundershock |
| `ApexOS-<Edition>-<arch>.iso` (M29) | **Milestone 29**: upgrading from a running ApexOS (and from Windows and Linux in M38), icon sets, Metro 2015 |
| `ApexPlus.iso` (M28) | **Milestone 28**: Apex Plus: Theme Creator, Media Center, new themes and games |
| `ApexOS-<Edition>-<arch>.iso` (M27) | **Milestone 27**: Blue (bug fixes), Red (shutdown screens per era) and Pink (under the hood) |
| `ApexOS-<Edition>-<arch>.iso` (M26) | **Milestone 26**: five boot screens and five login screens to choose from in Personalize (Windows 11, 8, 10, Vista/7 and XP looks; Fluent's by default), the lock screen of Windows 8 to 11, and Start menus that fade in (Aero, Kid's Toy) or slide up (Fluent, Metro) |
| `ApexOS-<Edition>-<arch>.iso` (M25) | **Milestone 25**: a thin taskbar (Aero's orb stands out of it like Vista's), programs pinned to the taskbar, icon-only buttons that combine by program (or not), a Windows 7 network chooser with Wi-Fi (WPA2-Personal) and a simulated adapter to try it, detection of Intel Wi-Fi cards, and Theme Creator in Ultimate: your own themes as .apxtheme files that install on any edition but Server |
| `ApexOS-<Edition>-<arch>.iso` (M24) | **Milestone 24**: deeper Kid's Toy (XP Luna) and Classic (Windows 9x) taskbars and Start buttons, a Windows 9x Start menu with the banner down its side (Classic's default, and a choice for every theme in Taskbar Properties), a Windows 10 Start menu for Metro and a Windows 11 one for Fluent; Control Panel by category or icons, centred, with search; System Information like Windows 7's; Select, Text, Crop, Rotate and Zoom in Apex Paint; Custom fields, sound and keyboard play in Minesweeper; Vegas scoring, timed games, card backs and Hint in Solitaire; Update and History in Apex Security; Services and Performance Monitor in Administrative Tools |
| `ApexOS-<Edition>-<arch>.iso` (M23) | **Milestone 23**: exFAT and NTFS drives (read and write) next to FAT, GPT disks, SATA (AHCI) disks and DVD drives, USB keyboards and mice, USB 3 (xHCI) controllers and USB hubs, starting from a USB drive made in Rufus's **ISO Image** mode as well as DD mode, and NVIDIA and AMD cards named by family on the Standard VGA driver |
| `ApexOS-<Edition>-<arch>.iso` (M22) | **Milestone 22**: a Welcome screen picture of its own that fits any screen, ApexOS's own startup sound (fixed, like Windows 7's) with Logon, Logoff and Exit sounds in the schemes, a smooth fade from Welcome to the desktop, several Computer windows at once, clean boot screens on VirtualBox's SVGA adapters, a CD's SETUP.EXE always the one on the disc in the drive; edition wallpapers, Login Screen or Login Box, themes by edition, a Start logo per theme; Intel HD Audio, starting from a USB drive (Rufus, DD mode), and a Standard VGA driver for real PCs (Intel HD Graphics) with the VirtualBox driver coming with Guest Additions |
| `ApexOffice-<Edition>.iso` (M22) | **Apex Office 2.0 in four editions**, each on its own disc and taking its own product keys: Personal (Write, Sheets, Show, Mail, Pages), Professional (Write, Sheets, Show, Mail, Forms, Publish, Base, Notebook), Web (Mail, Pages, Publish) and Complete (all of them, plus Workspace) |
| `ApexOffice.iso` (M21) | **Apex Office 2.0**, in the style of Office 2010: the Ribbon, Backstage view and 17 font families across Apex Write, Sheets and Show, and eight new programs - Apex Publish (Publisher), Apex Notebook (OneNote), Apex Base (Access), Apex Mail (Outlook), Apex Forms Designer and Filler (InfoPath), Apex Workspace (SharePoint Workspace) and Apex Pages (FrontPage). The M21 edition discs are the same system as M20, with Apex Office 2.0 built into Ultimate |
| `ApexOS-<Edition>-x86.iso` | **Milestone 20, 32-bit**: one disc per edition - `Home`, `Professional`, `Workstation`, `Server`, `MediaCenter` (Apex Media Center, like Windows XP Media Center Edition) and `Ultimate` (Home and Professional, Media Center, and Apex Office and Apex Games built in) - each taking only its own product keys; `ApexOS-Full-x86.iso` is the default disc |
| `ApexOS-<Edition>-x86-64.iso` | **Milestone 20, 64-bit**: the same six editions with a 64-bit kernel; 64-bit Windows programs (reported as Windows 11), 32-bit Windows programs through WoW64, and 32-bit POSIX programs (the games) in compatibility mode; `ApexOS-Full-x86-64.iso` is the default disc |
| `ApexGuestAdditions.iso`, `ApexOffice.iso`, `ApexGames.iso` (M20) | One disc for both kinds of ApexOS: `Setup-x86.exe` for 32-bit, `Setup-x86-64.exe` for 64-bit |
| `ApexOS-M19.iso` | Apex Browser lays out modern pages (flexbox, CSS grid, absolute, fixed and relative positioning, box-sizing, rounded corners, `overflow: hidden`, `srcset` pictures), a CD swapped in the drive shows its own files, Setup always starts in Fluent at 1024 x 768, the screen follows the VirtualBox window only with Apex Guest Additions, twenty new account pictures, a scroll bar in All Programs, and selection rectangles that start beside the items in Computer |
| `ApexOS-Server-M19.iso` | ApexOS Server for Milestone 19 |
| `ApexOS-M18.iso` | Windows programs built with Visual C++ 2015-2022 (the Universal CRT, vcruntime140, Vista-to-Windows 10 kernel32/user32, uxtheme, dwmapi, shcore), a boot screen of its own for Setup, First Boot (your account, theme and network on the first start, ending with a thank-you), deeper window shadows and a glossier Aero taskbar and orb, new wallpapers for every theme, the Eco theme, and a fix for the crash when installing Apex Office |
| `ApexOS-Server-M18.iso` | ApexOS Server for Milestone 18 |
| `ApexOS-M17.iso` | Windows programs (a Win32 subsystem: kernel32, user32, gdi32, comctl32, comdlg32, shell32, msvcrt, winmm, Winsock and more, each program in its own address space), Apex Guest Additions on a disc of their own (`ApexGuestAdditions.iso`: shared clipboard, shared folders, drag and drop from the host), Administrative Tools (Disk Management, Event Viewer, Network Utilities, System), the Apex Security antivirus, JavaScript and CSS tables in Apex Browser, a File Explorer-style Computer with your folders, drag and drop and shortcuts, and editions picked by the product key (Home, Professional, Workstation with the SysAdmin Console and Apex Server Connect) |
| `ApexOS-Server-M17.iso` | **ApexOS Server**, on its own disc with its own product keys: a bare system with Server Manager and three roles (File Server, Web Server, Remote Administration) |
| `ApexGuestAdditions.iso` | Apex Guest Additions for ApexOS M17 in VirtualBox, installed with their own Setup: shared clipboard, shared folders, drag and drop |
| `ApexOS-M16.iso` | Games at full speed (a PM-timer clock, a write-combined frame buffer, sound priority, crackle-free buffers, Ctrl+Shift+F frame rate), plus VirtualBox's VMSVGA/VBoxSVGA adapters and QEMU's virtio-gpu (any resolution, auto-resize, a hardware pointer), Windows 7-style window animations, and an experimental 3D-accelerated desktop (SVGA3D in VirtualBox, VirGL in QEMU) |
| `ApexOS-M15.iso` | The installer environment: the disc starts into Setup (like Windows PE) with a product key, license, upgrade or custom install, a disk utility (new, delete, format partitions), feature selection, your account, picture, theme and background, Startup Repair, and Shift+F10 for a Command Prompt |
| `ApexOS-M14.iso` | 3D and games: Apex GL (OpenGL, drawn by the CPU), game windows with mouse capture, game sound, the POSIX layer (C and C++) that runs ported programs, and crash protection |
| `ApexGames.iso` | Games for ApexOS M14, installed with their own Setup: ClassiCube, RetroArch and UZDoom |
| `ApexOS-M13.iso` | Programs: ApexOS runs separate `.EXE` programs (a program loader and an SDK), installs and removes them (Programs and Features), and adds them to the Start menu |
| `ApexOffice.iso` | **Apex Office**, a separate disc you install on ApexOS M13: Apex Write, Apex Sheets and Apex Show |
| `ApexOS-M12.iso` | Networking (Ethernet, TCP/IP, DHCP, DNS, TLS 1.2) and Apex Browser, its own web browser; Network settings; `ipconfig`, `ping`, `nslookup` and `curl` |
| `ApexOS-M11.iso` | Pictures: Paint opens and saves PNG, JPG and GIF, and the new Photos app; MP3s in Media Player; floppy disks, Zip drives and USB drives; a Garbage Bin on every drive; 3D Pinball - Space Cadet |
| `ApexOS-M10.iso` | The Garbage Bin, Apex Paint, Solitaire, Media Player with Sample Music, and Apex Pinball |
| `ApexOS-M9.iso` | User accounts, the Welcome screen, Run as administrator and User Account Control, a Windows 7-style Start menu, Task Manager |
| `ApexOS-M8.iso` | Theme families: Fluent (new default), Aero, Metro, Kid's Toy and Classic |
| `ApexOS-M7.iso` | Control Panel: screen resolution, desktop background and window colour, taskbar settings, screen savers |
| `ApexOS-M6.iso` | System sounds and sound schemes, proper error dialogs, the copy/move progress window, drive Properties, the desktop right-click menu and desktop files |

The source for each milestone is tagged in git (`m1`, `m2`, `m3`, `m4-notepad`, `m4`, `m5`, `m6`, `m7`, `m8`, `m9`, `m10`, `m11`, `m12`, `m13`, `m14`, `m15`, `m16`, `m17`, `m18`, `m19`, `m20`, `m21`, `m22`, `m23`, `m24`, `m25`, `m26`, `m27-blue`, `m27-red`, `m28-plus`, `m29` ... `m36`, `m38`), so any of them can be
rebuilt. The source from Milestone 23 on was lost with an old workspace and rebuilt from the
released discs; the `m38` tag is the rebuilt source, which builds the same discs.

Releases come as zips: `ApexOS-x86-64.zip` and `ApexOS-x86.zip` (the edition discs and
ProductKeys.txt), `ApexOSExtras.zip` (Guest Additions, Apex Live, Apex Games, Apex Plus) and
`ApexOffice.zip` (the four Apex Office editions).

## ApexOS 2003 add-on packs

Separate disks, each with its own Setup (`make packs`, then `tools/mkpacks.py` builds the images
in `build/packs`). Every program is an .EXE of its own with its own files; the packs only share
Setup and `packs/common` (code they're built with). Release: `ApexOS2003-Packs.zip`.

| Disk | Programs |
|---|---|
| `MESSENGR.IMG` (floppy) | **Apex Messenger 4.0**: sign in, contacts with status and personal messages, conversations with emoticons, nudges and a typing indicator, saved history; the contacts (and ApexBot, who knows the time, the date, sums, jokes and facts) live in the program |
| `CLEANUP.IMG` (floppy) | **Desktop Cleanup Wizard**: finds the desktop shortcuts you haven't used and moves them to Unused Desktop Shortcuts; offers itself again every 60 days |
| `PWRTOYS.IMG` (floppy) | **Apex PowerToys**: Tweak UI, Image Resizer, Power Calculator (functions, variables, graphs, conversions), HTML Slide Show Wizard, and SyncToy (synchronize, echo or contribute between two folders) |
| `MM2003.ISO` (CD) | **ApexOS 2003 Multimedia**: Movie Maker 2 (video clips and pictures, titles and rolling credits, transitions, video effects and captions, music; AVI out), Photo Story (pictures with words, pan and zoom, and music - a song of yours or music it makes - as an AVI), Music Mixer (songs from 22 synthesized loops on six tracks; WAV out), CD Burner Wizard (data CDs as .iso, audio CDs as .bin + .cue, copies of CDs, round CD labels to save or print). Sample pictures, music and a sample video made for the CD |
| `PINTABLE.ISO` (CD) | **Apex Pinball Tables**: five new tables for 3D Pinball - Grid Runner, The Future We Were Promised, The Apex Guard, Pixel Quest and Christmas Eve Express - each with its own art, lights, palette, sounds and music, and its own high scores. `tools/mkpintables.py` makes them: the playfield is painted from Space Cadet's depth map (the walls and ramps the physics uses), every part is redrawn from its shape, and the sounds and music are synthesized. The Apex Guard art is in `assets/pintables` |
| `BOARD3D.ISO` (CD) | **Apex Board Games**: Backgammon (Beginner or Expert, undo, statistics) and Checkers 3D (a board you turn, tilt and zoom) |

ApexOS 2003 itself gained: Pinball plays a table from another folder (`ShPinballPlayTable`, used
by Apex Pinball Tables) and keeps each table's settings and scores apart; `CdWriteImage` makes a
disc image of any folder (the CD Writing Wizard and the CD Burner Wizard use it); a program's
icon may be in a sub-folder of its product; and a floppy that is changed in the drive is noticed
the next time a file on it is opened (as CDs were).

## Running it in VirtualBox

1. **New VM**: Name `ApexOS`, Type **Other**, Version **Other/Unknown** (32-bit).
2. **Memory**: 256 MB (64 MB minimum).
   **Hard disk**: create a new disk of any size from 64 MB up (2 GB is plenty).
   It can be on the **IDE** or the **SATA (AHCI)** controller.
3. **System → Motherboard**:
   - Pointing Device: **PS/2 Mouse**. The USB tablet is not supported yet.
   - Enable EFI: **off**.
4. **Display**: Graphics Controller **VBoxVGA** or **VMSVGA**, 16 MB+ video memory.
5. **Audio**: Audio Controller **ICH AC97** or **SoundBlaster 16**. Intel HD Audio is not
   supported yet.
6. **Network**: Adapter 1 enabled, **Attached to: NAT**. The adapter type can stay at the default
   **PCnet-FAST III**; **Intel PRO/1000 MT Desktop** works too (both are supported). There is no
   Wi-Fi in a virtual machine: VirtualBox gives the VM a wired adapter and shares your
   computer's connection (Wi-Fi or not) through it.
7. **Storage**: put the ISO you want to test (for example `ApexOS-M5.iso`) in the optical drive.
   For floppy disks, add a **Floppy** controller with a floppy drive (and a `.img` disk image in
   it, or none: you can insert one later from the Devices menu).
   For USB drives, choose **USB → USB 2.0 (OHCI + EHCI) Controller** or **USB 1.1 (OHCI)**; the
   USB 3.0 (xHCI) controller isn't supported yet. Then plug a stick in from **Devices → USB**.
8. Start the VM. After the boot animation the desktop appears and **Install ApexOS** opens.

### Installing ApexOS (Milestone 15)

Starting from the disc, ApexOS comes up in its **Setup environment**, the way a Windows disc starts
Windows PE: no taskbar, desktop or Start menu, just Setup on its own background. **Shift+F10** opens
a Command Prompt at any point.

1. **Welcome**: **Install now**, **Repair your computer**, or **Try ApexOS without installing**
   (that goes on to the live desktop; its **Install ApexOS** icon brings Setup back).
2. **Product key**: type one of the keys below (the dashes are added for you). The key picks the
   edition: Home, Professional or Workstation (or, on the Server disc, ApexOS Server).
3. **License terms**: tick *I accept the license terms*.
4. **Type**: **Upgrade** keeps your accounts, files, settings and programs and replaces the system
   files of an ApexOS found on disk 0; **Custom (advanced)** is a new installation.
5. **Where**: the disk utility lists every disk with its partitions and unallocated space (total
   size, free space, type). **New** makes a FAT32 partition of the size you type, **Delete** and
   **Format** ask first, **Refresh** rereads the disks. Pick a partition or unallocated space on
   disk 0 (unallocated space gets a new partition). An ApexOS already on the partition is kept
   in `ApexOS.old`, like `Windows.old`.
6. **Features**: Apex Paint, Apex Browser, Photos and Media Player with the samples, Games,
   all the desktop backgrounds, and the extra sound schemes. What you leave out isn't copied
   and doesn't show on the Start menu.
7. **Account**: user name, password (optional; with one, the Welcome screen asks for it), your
   picture and the computer name.
8. **Theme**: any of the 13 themes and a background (the theme's own, another picture, or a
   colour), with a preview.
9. **Summary**, then **Install**. Setup copies ApexOS, writes the boot manager, saves your
   settings and restarts by itself after 10 seconds. The partition ApexOS is on becomes **C:**.
   If the disc is still in the drive, it says *"Press any key to boot from CD or DVD..."*; don't
   press anything and the installed ApexOS starts.

**Repair your computer** has **Startup Repair** (rewrites the boot manager for the ApexOS on disk 0),
**Disk Utility**, **Command Prompt** and **Restart**.

#### Product keys

| # | Key | Edition |
|---|---|---|
| 1 | `XYGK2-R7P9W-44PF7-4KXRK-BYG3V` | ApexOS Professional |
| 2 | `89F7B-YCBB7-V4Q7V-Q664X-TC7YD` | ApexOS Home |
| 3 | `BDD3H-4HG84-DPCMT-FXGW7-G4G2P` | ApexOS Workstation |
| 4 | `CYQGD-T4YKX-MP6BJ-KKQ47-6RTP7` | ApexOS Professional |
| 5 | `GQX2D-Q6MJF-3J7H3-8J86H-FVPGX` | ApexOS Home |
| 6 | `7K9GF-FYRP2-HPW3H-Y72CB-HTW3T` | ApexOS Workstation |
| 7 | `WVGJX-68GJ9-F888W-YX3KD-DBRXM` | ApexOS Professional |
| 8 | `KV38C-B2MB9-V9DHG-R3YTM-R4D23` | ApexOS Home |
| 9 | `YTRRF-9G39X-97K6Q-RBCMQ-YXHVW` | ApexOS Workstation |
| 10 | `VYK2H-HH8VF-JYMR6-7KMGH-8BY9B` | ApexOS Professional |

They are also in `docs/ProductKeys.txt`. A key is a checksum, not copy protection: the third
character picks the edition and the last five check the first twenty (`apexwin/prodkey.c`).
`python3 tools/mkkeys.py` makes more, and `tools/mkkeys.py check KEY` tests one.

### Editions and ApexOS Server (Milestone 17)

The product key decides what gets installed:

| Edition | What it has |
|---|---|
| **Home** | The basics and everything for home: Apex Browser, Paint, Photos, Media Player, the games, Notepad, Command Prompt, Task Manager, Apex Security. No Administrative Tools |
| **Professional** | Home, plus Administrative Tools (Disk Management, Event Viewer, Network Utilities, System) |
| **Workstation** | Professional, plus the tools for ApexOS Servers: the **SysAdmin Console** and **Apex Server Connect** |
| **Server** | On its own disc, `ApexOS-Server-M17.iso`, with its own keys. Very bare: no games, Paint, Photos, Media Player or Browser. Administrative Tools, **Server Manager** and the server roles |

ApexOS Server keys (they only work on the Server disc, and client keys only on the client disc):

| # | Key | Edition |
|---|---|---|
| 11 | `YGQBX-C3T34-3GXHB-GDKYJ-3V3HY` | ApexOS Server |
| 12 | `CFFVR-MPCHB-VWF8D-K27MH-XKG9M` | ApexOS Server |
| 13 | `4GHF8-XYBBF-2XHTJ-HV63T-9DR7D` | ApexOS Server |
| 14 | `J4PHP-HJF8T-TT7F7-FQR3Q-6JQGB` | ApexOS Server |
| 15 | `X3R72-TD7MD-DVB3V-V6967-W86BQ` | ApexOS Server |

`python3 tools/mkkeys.py server 5` makes more. An ApexOS installed before Milestone 15 (no key) is a
Workstation. The desktop of ApexOS Server says so in the corner, like Windows Server.

**Server Manager** (Start menu, or Control Panel) has four pages: the **Dashboard** with the three
roles (each with its state and a Turn on / Turn off button), **File Shares** (new share, stop
sharing, open the folder), **Web Server** (the site's folder and address, edit the home page) and
**Sessions and Activity** (who's connected, and a log of what the roles did). The roles start
with the server, before anyone signs in; `C:\ApexOS\SrvRoles.ini` keeps them. The first start
makes a `Public` share (`C:\Shares\Public`) and a home page in `C:\Inetpub\wwwroot`.

| Role | Port | What it does |
|---|---|---|
| File Server | TCP 4040 | Shared folders, for Apex Server Connect: list, download, upload, new folder, delete |
| Web Server | TCP 80 | A static web site, like IIS: `index.htm` is a folder's home page; HTML, CSS, JavaScript, pictures and sounds go out with their types; 404 for the rest |
| Remote Administration | TCP 4040 | For the SysAdmin Console: the server's name, address, uptime, memory and roles, its event log, who's connected; and with an administrator's account: roles on and off, a message on the server's screen, restart and shut down |

Both tools on a Workstation start with a bar: the server's name or address, and the user name and
password of an **account on the server** (Control Panel > User Accounts there). **Apex Server
Connect** lists the server's shares, opens folders (double-click or Enter, Backspace goes up),
downloads files to your Downloads folder, uploads a file, makes folders and deletes. Files up to 16 MB
go across. Its protocol, the Apex Server Protocol, is plain text lines (`apexwin/asp.h`), like
POP3 or FTP, and nothing is encrypted: it's for a home or office network.

To try it in VirtualBox: install ApexOS Server in one VM and ApexOS Workstation in another, put both
network adapters on the same **NAT Network** or **Internal Network** (or Host-only), and connect
to the server's address (Server Manager shows it). On one machine, `127.0.0.1` works too: the
TCP/IP stack has a loopback.

### Advanced Boot Options (F8)

Press **F8** while ApexOS is starting (right after the VirtualBox logo) for the Advanced Boot
Options menu. Use the arrow keys and Enter:

| Option | Starts ApexOS... |
|---|---|
| Safe Mode | with only the core drivers: no sound, no disks or USB, no mouse integration |
| Start without sound drivers | without the sound card drivers |
| Start without disk drivers | without hard disk, CD, floppy and USB drivers (no drives at all) |
| Start without mouse integration | with the plain PS/2 mouse driver only |
| Start with simulated Wi-Fi (test networks) | with a pretend Wi-Fi adapter and test networks |
| Show boot messages (for troubleshooting) | showing its startup messages instead of the animation, until the desktop: if a PC stops while starting, the last lines say where |
| Start ApexOS Normally | as usual |

These switch off one part at a time, so if something misbehaves you can find out which part is
responsible. **System Information** (start menu) shows one coloured dot per feature:

- green: working
- amber: needs setting up (for example a blank hard disk)
- gray: turned off from Advanced Boot Options
- red: not found

### Drive C:

Setup creates drive C: when it installs ApexOS. When you run ApexOS from the disc without
installing, you can still set up a blank disk in **Computer** with **Set up as C: (FAT32)**.
Drive C: uses FAT32, the same format Windows and Linux can read. You can:

- create folders and files
- rename them with F2, or by typing straight after creating them
- delete them (it asks first)
- browse the CD on D:

Everything is written to the disk immediately, so it survives a restart.

The mouse moves freely in and out of the window when mouse integration is on (the default). If integration is off, click inside the VM to capture the mouse; the Host key
(Right Ctrl) releases it.

### Windows and themes (Milestone 3)

- **Resize** a window by dragging any edge or corner. The cursor changes to a resize arrow.
- **Maximize** with the middle caption button or by double-clicking the title bar. Do the same
  again to restore it.
- **Aero Snap**: drag a window by its title bar to the left or right edge of the screen to fill
  that half, or to the top edge to maximize. A glass outline shows where it will go. Drag it off
  again to get its old size back.
- **Right-click** the desktop (Open Computer, Refresh, Personalize) or inside Computer (Open,
  Rename, Delete, New folder, New text file, Up one level, Refresh).
- **Alt+Tab** switches windows, **Alt+F4** closes the active one, and the thin strip at the right
  end of the taskbar minimizes everything (click it again to bring them back).
- **Personalize** (start menu or desktop right-click) has the five themes: **Aurora**, **Meadow**,
  **Lagoon**, **Sunset** and **Midnight**. Each one changes the wallpaper, the glass colour, the
  taskbar and the selection highlights. Below them you can set the glass colour intensity and
  turn transparency off. The left and right arrow keys also switch themes.

Your choices are saved to `C:\ApexOS\settings.ini` and come back after a restart. This needs the
hard disk to be set up as C: first. Without it (or in Safe Mode) the theme still changes, it just
isn't kept.

### Notepad (Milestone 4)

Open it from the start menu, or double-click a text file (`.txt`, `.ini`, `.log`, `.md` and
similar) in Computer. Right-click any file and choose **Open with Notepad** to open other kinds.

- **File**: New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S), Save As (Ctrl+Shift+S), Exit. Save As
  adds `.txt` when you don't type an extension and asks before replacing a file.
- **Edit**: Undo (Ctrl+Z, press it again to redo, like Windows Notepad), Cut, Copy, Paste,
  Delete, Find (Ctrl+F, then F3 for the next match), Replace (Ctrl+H, replaces every match),
  Go To line (Ctrl+G), Select All (Ctrl+A) and Time/Date (F5).
- **Format → Word Wrap** and **View → Status Bar** (line, column, line-end style, encoding).
- Select with the mouse or Shift+arrows; double-click selects a word. Ctrl+arrows jump by word,
  Ctrl+Home/End go to the start or end. Right-click the text for Cut/Copy/Paste.
- Files keep their encoding (UTF-8 with or without BOM, UTF-16, or ANSI) and their line ends
  (Windows CRLF or Unix LF). The limit is 4 MB.
- If you close Notepad, open another file or restart with unsaved changes, it asks whether to
  save them first. Files are saved on C:; the CD (D:) is read-only.

Notepad runs as a single window for now; opening another file replaces the current one.

### Command Prompt (Milestone 4)

Start menu → **Command Prompt**. It works like cmd.exe on the real drives:

| Command | Does |
|---|---|
| `dir [path] [/w] [/b]` | lists a folder (wildcards work: `dir *.txt`) |
| `cd path`, `cd ..`, `cd \`, `C:` / `D:` | changes folder or drive |
| `md`, `rd [/s] [/q]` | makes or removes folders (`md a\b\c` makes them all) |
| `del [/q]`, `copy [/y]`, `move [/y]`, `ren` | file operations, with wildcards |
| `type`, `more`, `find [/i /c /n /v] "text" file` | shows or searches files |
| `tree [/f]` | draws the folder tree |
| `echo`, `cls`, `color 0a`, `title` | output and look |
| `ver`, `vol`, `date`, `time`, `mem`, `tasklist`, `systeminfo`, `whoami`, `hostname` | information |
| `notepad [file]`, `start name`, `explorer [path]`, `minesweeper` | opens apps, files and folders |
| `shutdown /s` or `/r`, `exit`, `help [command]` | |

- `command > file.txt` writes the output to a file, and `>>` adds to the end of it.
- A `.bat` file runs its commands one per line (`@echo off`, `rem` and `::` work).
- Up/Down recall earlier commands, Tab completes file names (press it again for the next match),
  Esc clears the line, Ctrl+C abandons it, Ctrl+V pastes. Page Up/Down and the mouse wheel scroll
  back through the output.
- `del *` and `rd /s` ask "Are you sure (Y/N)?" first, like Windows.

### Minesweeper (Milestone 4)

Start menu → **Minesweeper**. Beginner (9×9, 10 mines), Intermediate (16×16, 40) and Expert
(30×16, 99) are on the Game menu.

- Left-click opens a square. The first click is always safe.
- Right-click places a flag, then a question mark (Game → Marks turns question marks off).
- Click a number whose mines are all flagged to open the squares around it.
- F2 or the smiley starts a new game. F4 shows best times and win counts, which are saved on C:.
- The tiles take the colour of the current theme.

*Optional*: to save the kernel debug log, go to Settings → Serial Ports, enable COM1 and choose
Raw File.

### Milestone 38

**Starting on UEFI PCs.** Every disc now carries a UEFI boot manager next to the BIOS one:
`BOOTX64.EFI` (shim) loads ApexOS's own `grubx64.efi` on 64-bit firmware, and `BOOTIA32.EFI` starts
32-bit firmware (some tablets). Both find the boot files on the disc, a DD-mode or ISO-mode USB
drive or the hard disk, read the display's EDID, and hand over to the same APXLDR the BIOS uses,
so F8 and everything after it is unchanged. Setup and Startup Repair copy the UEFI files to
`C:\EFI\BOOT`, so an installed ApexOS starts on UEFI too.

With **Secure Boot** on, the first start shows MokManager: choose *Enroll key from disk* and pick
`ENROLL_APEXOS_KEY.cer` from the disc's root, then restart. The rebuilt source signs with a new
key, so a PC that enrolled the older Milestone 38 key needs this new one enrolled once.

**Rufus ISO Image mode** works for BIOS and UEFI: Rufus copies the files to a FAT32 stick, and
ApexOS starts from them (the `MTLD_F32` loader under BIOS), then reads the stick as its disc.

**Apex Thundershock Options** (the menu → *Options...*): *Run JavaScript*, *Use the pages' style
sheets (CSS)*, *Show pictures* and *Use modern web standards* (flex and grid layouts, sticky and
fixed boxes), all on by default, and which site the address bar searches with. Changing them
reloads the page. They are kept in `C:\ApexOS\thundershock.ini`. On every edition that has
Thundershock (all but Server).

Also: the speech engine moved into SPEECH.DLL, with SAPI 4 and SAPI 5 for Windows programs;
game controllers (USB HID); printing (Notepad's *Print...*, Ctrl+P); Apex Firewall; ext4 drives
(read-only); the Start menu's opening animation; Vista's overhanging orb on the thin Aero
taskbar; Setup for Windows (`SETUP-WINDOWS.EXE`) and Linux (`Setup-Linux`) in the disc's root,
to upgrade or prepare an install from another system.

**Sound schemes, each with its own startup sound.** *Fluent (Default)* is the new default. The
others: *Aero* (light and open: glassy bells, a stream, a bird far off), *Classic* (a 90s sound card:
FM pianos and bells, a big synth-string swell), *Metro* (short, clean digital tones), *Metro 2015*
(soft glassy marimba; it comes with Apex Plus's themes), *Kid's Toy*, *Space*, *Underwater*, *Field*
and *ApexOS Original* (the sounds ApexOS had before). Picking a theme picks its family's scheme
(Metro 2015's look gets Metro 2015 when Apex Plus is there), unless the sounds were chosen by hand
or are one of the non-theme schemes. *Play ApexOS Startup sound* still turns the startup sound off.
All of them are synthesized by `tools/mkschemes.py`; Space, Underwater and Field are Setup's
optional *More sound schemes*.

**Setup picks the file system**: FAT32, exFAT or NTFS (the disk page's *File system:*), for a new
partition and for *Format*. With exFAT or NTFS in unallocated space, Setup adds a 100 MB *System
Reserved* partition (FAT32, an EFI system partition without a drive letter) after ApexOS's, which
UEFI PCs start from. ApexOS formats exFAT and NTFS itself (`fs/exfat/exfatfmt.c`,
`fs/ntfs/ntfsfmt.c`); an NTFS system drive that ApexOS didn't close cleanly (a power cut) stays
writable when Windows hasn't touched it since.

**Apex Internal PC is quicker**: the virtual processor gives the real one back while the guest is
idle (it used to spin, slowing everything else), runs a step below ordinary programs so the rest of
ApexOS stays responsive with MS-DOS and Windows 9x guests (which never idle), and Bochs is built
with -O3.

### Milestones 31 to 37

- **M31**: QuickJS (ES2023, modules, async) replaced Duktape, TLS 1.3, gzip and deflate, WebP and
  SVG pictures, :hover and :focus, `position: sticky` and `fixed`, multi-stop and radial gradients.
- **M32**: Apex Live on its own disc (Film Editor, Family Controls, Chat and Chat Server, the Live
  Toolbar in Thundershock, Journal Writer, Live Slideshow), AVI playback in Media Center, and
  redrawn boot and logon screens.
- **M33**: ApexZIP and compressed (zipped) folders in Computer; Thundershock 3.1 with fetch,
  XMLHttpRequest and cookies (React and jQuery pages work).
- **M34**: Apex Internal PC, like Windows Virtual PC, built on Bochs, in Professional, Workstation
  and Ultimate (only those edition discs carry it). Its New Virtual PC wizard has settings for
  ApexOS, Windows 2000 and XP, Windows NT 4.0 (a Pentium II, which NT 4.0 knows), Windows 95, 98
  and Me, MS-DOS and FreeDOS, and Linux.
- **M35**: real PCs: ACPI with batteries, the lid and brightness keys; Intel and Realtek Ethernet;
  the firmware's display modes; 1.5 GB of RAM mapped directly.
- **M36**: time zones and internet time, virtual desktops and Task View, hot corners, Apex Search
  and Quick Look, Command Prompt tabs, processor power saving.
- **M37**: Ease of Access: Narrator, Magnifier, high contrast and colour filters, the On-Screen
  Keyboard, scaling to 300%.

### Milestone 38: Enterprise, Business and Embedded

Three more editions (keys 25-36 in ProductKeys.txt; ApexOS-Organizations.zip in the release). Each
has a plain boot screen in its colour and logs on with the Login Box only, like Server.

- **ApexOS Enterprise** (purple): everything in Professional and Workstation, plus **Remote Desktop
  Connection** (see and work another Enterprise PC's desktop over TCP port 3390, once "Allow remote
  connections" is ticked there; `name:port` works too), **System Inventory** (a report of the
  hardware, drives, network, programs, accounts and policies, saved or copied) and **Policy Editor**
  (turn off the Command Prompt, Control Panel, Run, Task Manager, theme changes or games for
  standard users). Fluent and Classic only, and the ApexOS logo background, always.
- **ApexOS Business** (dark grey): Professional and Workstation, with Apex Office Complete built in and
  set up while ApexOS installs, like Ultimate's.
- **ApexOS Embedded** (red): for tills and kiosks - Classic only, no sample media, voices, Pinball,
  Paint, browser or games, so the disc is half the size. **Theater POS** sells movie tickets and
  snacks (cash with change, card, receipts, today's report) and is set up in Manager (PIN 1234):
  the theater's name, colours, light or dark, tax, prices, movies, showtimes and snacks. It starts
  by itself from the **Startup folder**: every edition now runs the shortcuts in your
  `C:\Users\<name>\Startup` folder and in `\SystemRoot\STARTUP` when the desktop appears.
- **ApexOS Starter**'s colour is now grey.

### Milestone 40: login screen backgrounds

Control Panel's **Login Screen** now has a **Background** section for the Fluent, Metro and Metro 2015
login screens: the screen's own design (as before), **a picture** (Browse opens `\SystemRoot\WEB`,
with the ApexOS wallpapers, but any BMP, PNG, JPG or GIF will do) or **a solid colour**. A picture
can be blurred behind the accounts, like Windows 11, and the lock screen can show the picture or
colour too instead of the desktop picture. The preview shows the sign-in screen or the lock screen.
It's the computer's setting, so it takes an administrator: the picture is copied to
`C:\ApexOS\logonpic.*` so the screen can show it before anyone logs on, and the choice is kept in
`logon.ini` (`Background=`, `BackColor=`, `BackBlur=`, `BackLock=`, `BackPicture=`).

Also fixed: the lock screen didn't go up when you pressed a key or clicked, until something else
redrew the screen (such as changing the resolution).

### Milestone 39: Student and Educator

Two editions for schools (keys 37-44 in ProductKeys.txt; ApexOS-Education.zip in the release). Both
are as bare as Embedded: Notepad, Apex Thundershock, the Command Prompt, Task Manager, the Control
Panel and Apex Security, but no games (not even Minesweeper or Pinball), Paint, media
programs, voices or sample media, so each disc is about 35 MB. Fluent Light and Fluent Dark are the
only themes (Dark by default), the background is always the edition's own, the boot screen is plain
and the Login Box is the only logon screen.

- **ApexOS Student** (white): for lab and classroom PCs. **Classroom Settings** in the Control Panel
  holds the class code (`APEXLAB` until an administrator changes it; kept in
  `C:\ApexOS\classroom.ini`) and shows when a teacher is watching. Apex Firewall lets the teacher in
  on TCP port 3391.
- **ApexOS Educator** (black): for teachers and staff, with **Classroom**. Type the lab's addresses
  (`10.0.0.10-40`, a full range or a list; the local network by default) and the class code, and
  Find shows a live picture of every Student PC in that class. Click one to pick it, or none for
  the whole class, then **Lock** ("Eyes on your teacher"), **Unlock**, **Send message**, **Open
  website** (in Thundershock), **Sign out** or **Restart**. Double-click a picture to see that PC
  full size and use its mouse and keyboard; **Back** shows the whole class again.

### Milestone 30

**ApexOS Starter** (ApexOS-Starter-x86.iso and -x86-64.iso; keys 21-24 in ProductKeys.txt), like
Windows 7 Starter: the essentials only - Apex Thundershock, Paint, Media Player, Solitaire, Minesweeper,
Notepad, Command Prompt, Task Manager, Control Panel and Apex Security - and one theme in two shades,
Fluent Light and Fluent Dark. No Photos, Pinball, Media Center, Administrative Tools, other themes or
installed themes; Apex Plus installs its games and Media Center on it, not its themes or Theme
Creator. Its boot screen's bar is orange. The keys for the other editions are unchanged.

**Apex Thundershock** - Apex Browser's new name, with a lightning-bolt icon and a new look:

- **Tabs**: up to ten, each with its own page, history and address. **Ctrl+T** opens one (or the +),
  **Ctrl+W** closes it (or its x), **Ctrl+Tab** / **Ctrl+Shift+Tab** move between them; a loading tab
  shows a spinner. Pages in other tabs keep loading.
- A storm-dark strip of tabs over a light toolbar with round buttons, a pill-shaped address bar
  (a lock for secure sites; it glows yellow while you type) and a menu (New tab, Close tab, Start page,
  About). A thin line of lightning yellow shows a page loading, and a bubble in the corner says where
  a link goes - no status bar, so pages get more room.
- A new start page, built with the new CSS below.
- Web standards in the engine: **calc()** now really calculates (+ - * /, brackets, mixing % with px,
  em, rem, vw...; it used to take the first term), **:nth-child(An+B)**, :nth-last-child,
  :nth-of-type, :nth-last-of-type, :first-of-type and :last-of-type, **linear-gradient()**
  backgrounds (any direction or angle, first to last colour) and **box-shadow**. It already had flex,
  grid, var(), media queries and JavaScript (Duktape).

Still missing for the modern web: TLS 1.3, compressed downloads (gzip), WebP and SVG pictures,
:hover, position: sticky, multi-stop gradients and modern JavaScript (ES2015+). Those are next for the
browser.

### Milestone 29

**Upgrading from a running ApexOS.** Every ApexOS disc now has a `SETUP.EXE` in its root. Put the disc
in a computer that already runs ApexOS (from the hard disk), open it in Computer and double-click
SETUP.EXE. It shows what's on the computer and what's on the disc, then:

1. makes a restore point (System Restore can take the computer back),
2. copies the new system files over C:\ApexOS - accounts, passwords, files, settings, themes and
   installed programs (Apex Office, Apex Plus, the games) are kept, and parts left out when ApexOS was
   installed stay left out,
3. writes the new start-up files in front of drive C: (and the UEFI ones in C:\EFI\BOOT),
4. offers to restart into the new version.

It works from Milestone 27 on (tested from 27 to 29). It refuses a disc for another edition (use the
Full disc or your edition's), an older disc, and the wrong architecture (an x86 disc's SETUP.EXE on a
64-bit ApexOS says so). Booting from the disc still installs or upgrades as before. Installing over
Windows or Linux is next.

**Icon sets.** Every icon - ApexOS's, Apex Office's and Apex Plus's - now comes in six styles:
Fluent (the usual ones), Metro Classic (flat), Metro 2015 (flat and light with a fine outline), Aero
(richer, with a glassy shine), Kid's Toy (bright, outlined, with a soft shadow) and Classic (chunky
256-colour pixels). They follow the theme, or pick one in Personalize → **Icons** (the new link along
the bottom). They're made by `tools/iconsets.py` from the same drawings, so every icon has every style.
Apex Office or Apex Plus installed before this milestone keeps its own icons until it's installed
again from a new disc; Personalize says so.

**Metro 2015** (Light and Dark), in the Metro tab beside Metro Light and Dark (Windows 8's look):
Windows 10's - plain white or near-black title bars edged with a line of the accent colour, the
title on the left, wide flat caption buttons with the red close, a near-black Start menu with tiles
and a dark taskbar, over beams of light (`tools/mkmetro15.py`).

**The rest:**

- **About ApexOS** (`apxver`, or `winver`): the edition with the family's logo, the version, build and
  architecture, Apex Plus if installed, and who it's licensed to.
- **Menus fade in** (about a seventh of a second), in every family but Classic, when animations are on.
- **Apex Office's splash screen**: the program's colour, mark and name and "Starting..." for a moment
  the first time it starts, like Office 2010's. A click or a key skips it.
- **A Custom tab in Personalize** for installed themes (.apxtheme), shown only once one is installed.
  Families with more than six themes page with arrows (Milestone 28).
- **Computer opens quickly**: it used to try reading the floppy drive every time it opened (twice),
  which on a real or VirtualBox floppy controller with no disk takes seconds. Now the floppy drive is
  only read when you open it, like Windows ("Double-click to open").

### Milestone 28 — Apex Plus

A new disc, **ApexPlus.iso**, in the spirit of Microsoft Plus!. Insert it in an installed ApexOS and
run the Setup for your ApexOS (Setup-x86.exe or Setup-x86-64.exe). Setup lists everything on the
disc and **skips what you already have**: Theme Creator on Ultimate, Media Center on Media Center
and Ultimate, and anything an earlier run installed. Everything goes in C:\Program Files\Apex Plus,
and Programs and Features removes it all again (a Plus theme in use falls back to your edition's
usual one). Apex Plus isn't for ApexOS Server.

**Themes**, each in its family's tab in Personalize (or `THEME 15`...`THEME 21`):

| Theme | Family | Look |
|---|---|---|
| Helvetica Aqua Aero | Aero | aqua glass with pinstripes and a gel shine; round gel caption buttons (red to close); bubbles under a sunlit sea |
| Liquid Glass | Aero | clear glass that bends the picture behind it near its edges like a lens, with a bright rim; round glass buttons; the taskbar and Start menu too |
| Classic Y2K | Classic | the turn of the century: warm grey buttons, a long navy-to-sky title fade, a steel blue desktop |
| Classic 80s | Classic | the first windowing PCs: white windows with thick black lines, solid blue title bars in the system font, no 3D, a dotted desktop |
| Cow Plex | Kid's Toy | black glass title bars and taskbar lit by an aqua line, over ribbons of light |
| Cow Slate | Kid's Toy | blue-grey stone, speckled, over layered slate |
| Cow Jade | Kid's Toy | polished green jade with a deep shine |

The Cows are named for the codename Windows Vista had before it was Vista (and its Plex, Slate and
Jade looks); all the pictures and art are ApexOS's own, drawn by `tools/mkplus.py`.

**Games**, in the Start menu's Games folder next to Solitaire (they share its cards and card backs):

- **Reversi**: you're black. Beginner, Intermediate or Expert (it looks ahead and values corners,
  edges and mobility), possible moves shown, Hint (H), Undo, the computer can go first.
- **FreeCell**: games 1 to 32000, dealt with the familiar shuffle (Select Game, F3), drag cards or
  runs (as many as the free cells and empty columns allow), double-click to send a card home or to
  a free cell, cards nobody can need go home by themselves, Undo, Restart, statistics.
- **Hearts**: you, Willow, Nico and Ezra. Pass three (left, right, across, none), the 2 of clubs
  leads, no points on the first trick, hearts must be broken, shooting the moon, to 100. Cards you
  can't play are dimmed, and the status bar says why when you try.
- **War**: click your deck; ties go to war (three down, one up). Auto Play plays it out.

**Theme Creator** and **Apex Media Center** come with Apex Plus for Home, Professional and
Workstation. They're part of ApexOS itself: Apex Plus switches them on.

### Milestone 27 — Red (what you see)

**Shutdown screens for each era** (Personalize → *Shutdown screen*, with a Preview button, or
`SCREENS SHUTDOWN` in the Command Prompt). *Match the theme* is the default; or pick one:

| Choice | What shutting down and restarting look like |
|---|---|
| **Fluent** (Windows 11 style) | the blurred wallpaper, darkened, a turning arc over "Shutting down" |
| **Metro Classic** (Windows 8 style) | your Start colour with the chasing dots |
| **Metro 2015** (Windows 10 style) | blue with the chasing dots |
| **Aero** (Windows Vista/7 style) | the Welcome picture, the ring of dots beside "Shutting down..." |
| **Kid's Toy** (Windows XP style) | the two-tone blue screen, "ApexOS is shutting down..." |
| **Classic** (Windows 9x style) | the logo on a sky, "ApexOS is shutting down. Please wait..." |

The rest, item by item:

20. **Shutdown and restart screens**, above. Logging off uses the login screen's own style.
21. **Taskbar thumbnails and Peek.** Rest the pointer on a taskbar button to see its windows
    (thumbnails in Aero, Metro and Fluent; a list of titles in Kid's Toy and Classic, as XP
    and 9x had). Rest on a thumbnail and the other windows turn to glass outlines; the same
    happens when you rest on Show desktop. Click to switch, or use the x to close.
22. **Alt+Tab in each family's style:** 9x's grey box of icons, XP's blue panel, Windows 7's
    glass with thumbnails, Windows 10's full-screen thumbnails, Windows 11's rounded panel.
    Tab and Shift+Tab move, Esc cancels, a click picks.
23. **Notifications, quick settings and the calendar.** Fluent: Win+A (or the speaker) opens
    Quick Settings, and Win+N (or the clock) opens the notifications over a calendar. Metro: the
    Action Center down the right. Aero, Kid's Toy and Classic: the clock opens a calendar.
    The tiles do real things: Wi-Fi, Airplane mode, **Night light** (a warmer screen),
    **Focus** (notifications collect quietly), Dark mode and All settings.
24. **Snap layouts** (Fluent): rest on a window's maximize button and pick a zone: halves,
    two-thirds and a third, three columns, a half and two quarters, quarters.
25. **Mica and acrylic** (Fluent): the active window's frame takes a hint of the wallpaper's
    colour; the taskbar, Start menu and panels are acrylic with a fine grain.
26. **A pointer and a sound scheme for each family:** a rounded Windows 11-like pointer for
    Fluent, a flat one for Metro, XP's shadowed one for Kid's Toy and a 1-bit one for Classic;
    new *Fluent*, *Metro* and *Kid's Toy* sound schemes (Aero keeps ApexOS Default, Classic gets
    Retro). Picking a theme switches the scheme unless you chose your sounds yourself.
27. **Dark mode for apps** (Personalize, or the Dark mode tile): every ApexOS window is drawn
    dark - Explorer, Control Panel, Notepad, the settings windows - while pictures, games,
    the browser and Windows programs keep their own colours.
28. **Desktop gadgets** (Aero themes; right-click the desktop → Gadgets): Clock, CPU Meter,
    Calendar and Slide Show. Drag them where you like; the x beside one closes it.
29. **Display scaling** (Display settings → *Scale*, or `SCALE`): 125%, 150% or 200%, on screens
    big enough to keep at least 800 × 600 of room. Things are drawn at the smaller size and
    enlarged smoothly, like Windows does for older programs.

**Fixed along the way:** the kernel had grown past the space the boot loader gives it on
x86-64 (the 64-bit disc wouldn't start); 270 KB of socket tables moved out of the kernel image,
and the build now stops with a clear message if it grows too far again.

### Milestone 27 — Pink (under the hood)

10. **Intel Wi-Fi, stage 2.** The driver now powers the chip up, resets it, powers it up again,
    holds it awake to read its internal registers, and checks and copies every section of the
    firmware into memory the chip can read. Actually starting the firmware sets up DMA, which
    isn't guessed at without a real card to try it on. Each step is timed and logged to
    `C:\ApexOS\Logs\IWL.LOG`: on the real machine, put the card's `iwlwifi-*.ucode` from
    linux-firmware in `C:\ApexOS\Firmware`, start ApexOS, and that file says how far it got.
11. **UEFI boot.** Every disc carries `\EFI\BOOT\BOOTX64.EFI` and `BOOTIA32.EFI` (an El Torito
    UEFI image too, and an EFI System Partition entry for USB sticks), and Setup puts them on
    drive C:, so ApexOS starts on UEFI PCs and in VirtualBox with *Enable EFI* ticked, from the
    disc or the hard disk. The ACPI and SMBIOS tables come from the firmware.
12. **NVMe drives.** M.2/PCIe SSDs (and VirtualBox's NVMe controller): install to them and
    start from them.
13. **ACPI power.** The power button (VirtualBox's *ACPI Shutdown*) shuts ApexOS down properly;
    the sleep button and *Sleep* in the Start menu turn the screen off until a key, the mouse
    or the power button; restart uses the ACPI reset register when there is one.
14. **A fairer scheduler.** Once a second, a thread that has been ready for 3 seconds without
    running (a background job behind busy programs) gets one double turn at priority 15, then
    drops back, so nothing waits for ever.
15. **More than one processor.** The other cores (from the ACPI tables) are started and kept as
    helpers for number-crunching: the blur behind glass and Mica is split between them. The
    kernel itself still runs its threads on one core: making every lock safe on several at once
    is a rewrite for another day. System Information, Task Manager and `systeminfo` show how many
    are working; Safe Mode uses one.
16. **Stop screens in the theme's style, and a crash report.** Fluent's black and Metro's blue
    sad face, Aero and Luna's console text on navy, Classic's grey title on blue, all in
    ApexOS's own words, with a percentage while the crash record is saved to the disk. After the
    restart the report goes to `C:\ApexOS\Logs\CRASH-<date>.LOG` (with the end of the kernel
    log), Event Viewer gets an Error, and a message offers to open it. Right Ctrl + Scroll Lock
    twice stops ApexOS on purpose, to try it.
17. **Disk check after an improper shutdown.** If C: wasn't shut down properly (or `CHKDSK /F`
    scheduled it), it's checked and repaired under the boot screen, *Scanning and repairing
    drive (C:)*, with the results in `C:\ApexOS\Logs\CHKDSK.LOG`. `CHKDSK` checks any FAT drive.
18. **System Restore** (Control Panel → System and Security, or `rstrui`). Restore points keep
    the settings, accounts, themes and installed programs, made before installing a program or
    a theme, weekly at sign-in, and by hand. Restoring removes programs installed since, makes
    an *Undo* point and restarts; the files go back before anything reads them.
19. **An automated test run.** `SELFTEST` in the Command Prompt runs ApexOS's own tests: text
    formatting, the pool, waits, threads, the scheduler's fairness, the helper processors and a
    file round trip on C:. `make test` boots both Full discs in QEMU (BIOS with one and two
    processors, UEFI when `OVMF64` points at OVMF) and runs it in each.

### Milestone 27 — Blue (bug fixes)

Milestone 27 comes in three colours, like Copland's plan: **Blue** is fixes, **Pink** is under the
hood, **Red** is what you see. This is Blue.

1. **The pointer lands where you aim.** The old acceleration jumped straight to 1.5× once a move
   was quick enough, so clicks drifted off small targets. It's now a smooth curve that keeps the
   fractions it would otherwise round away. A new **Mouse** applet (Control Panel → Hardware and
   Sound) sets the pointer speed, *Enhance pointer precision*, swapped buttons, and the
   double-click speed, with a folder to try it on.
2. **One outline on the password box** on the Windows 10 and 11 style login screens (it was drawn
   twice), and the Windows 8 style box has the rounded frame it should.
3. **No back arrow** on the Windows 8 style login screen when there's only one account to go
   back to.
4. **Security definitions have a real version**: 1.<milestone>.<signatures>, now 1.27.32, with
   nine new signatures (Petya, Locky, CryptoLocker, Sasser, Conficker, and more).
5. **Performance Monitor's thread count** no longer counts the idle thread, so it matches
   Services and Task Manager.
6. **Simulated Wi-Fi gets an address.** Its access point now runs a DHCP server (it lends
   192.168.77.50). When Wi-Fi joins and the cable has no address, Wi-Fi takes the traffic: the
   flyout says *Internet access*, the Local Area Connection line says Wi-Fi has the connection,
   and `ipconfig` shows a *Wireless LAN adapter Wi-Fi* section. Leaving Wi-Fi gives the cable
   back.
7. **No empty gap in Personalize on Server**: the window is shorter there, since Server has no
   boot or login screen choices.
8. **Theme Creator, tested end to end**: palette clicks, the custom colour box, the glass slider,
   Save As, Open, and Save and Install (with the replace prompt). The Open box now says
   *ApexOS themes (\*.apxtheme)* instead of *All files*.
9. **No compiler warnings** in either architecture: 64-bit pointer casts made explicit, unused
   code removed, the xHCI port registers properly `volatile` (they weren't — the pointer was),
   and the x64 unwinder reads its 32-bit operands without type-punning.

### Milestone 26

**Boot and login screens.** Personalize has a new "Boot and login screens" section with a choice
of five looks for each:

| Choice | Boot screen | Login screen |
|---|---|---|
| **Fluent** (Windows 11 style, the default) | the logo on black, an arc turning under it | the lock screen with the time centred at the top; then the blurred background, your round account picture, and a rounded password box |
| **Metro Classic** (Windows 8 style) | the logo, dots chasing round a ring | the lock screen with a big clock in the corner; then a coloured screen with your picture, your name and the password box beside it |
| **Metro 2015** (Windows 10 style) | the logo, the dots further down | the lock screen with the clock in the corner; then the blurred background with your round picture, and the other accounts in the bottom-left corner |
| **Aero** (Windows Vista/7 style) | four coloured lights swirl together into the glowing logo, "Starting ApexOS" | the Welcome screen as it was: account tiles on the logon picture |
| **Kid's Toy** (Windows XP style) | the previous boot screen: the logo and three blocks gliding along a bar | blue bands, the logo on the left, the accounts listed on the right, "Turn off ApexOS" in the corner |

The big clock, dates and names on these screens are drawn with fonts made at that size (a
120-pixel clock face and a 48-pixel light face), so they're as sharp as the rest of the text.

**ApexOS Server** has none of these choices: it always starts with its own plain boot screen (the
logo, "ApexOS Server", a thin bar and what's being started) and always asks you to log on with the
Login Box, like Windows Server.

The lock screen of the Windows 8 to 11 looks goes up when you click or press a key. Both choices
belong to the computer, so only an administrator can change them. If the Login Box (Control
Panel, Login Screen) is on, the login screen choice is greyed out, with a link to turn Login
Screen back on. The Command Prompt's `SCREENS` command shows and changes both too
(`screens boot 4`, `screens login 2`). The boot screen is chosen before any disk can be read, so the choice is also
written into the boot files in front of drive C:; starting from the disc always shows Setup's
own boot screen.

**Start menu animation.** With Aero and Kid's Toy the Start menu fades in, like Windows 7 and XP.
With Fluent and Metro it slides up out of the taskbar as it fades in, like Windows 10 and 11
(down, with the taskbar at the top). Classic shows it straight away, like Windows 95. Turning
off animations in the display settings turns this off too; hold Shift for slow motion.

**Fixes.** Since Milestone 25, the settings saved after the theme's name (the glass, taskbar
buttons, pinned programs and more) weren't read back at startup; they are again. Choosing
an installed custom theme in Personalize could adjust the glass slider instead.

### Milestone 25

**The taskbar, like Windows 7's.**

- **Thin taskbar**: "Use small taskbar buttons" in Taskbar Properties makes the taskbar thinner
  with small icons. Classic looks as it always did; with Aero the Start orb keeps its size and
  stands out above the bar, the way Windows Vista's did.
- **Pinning**: File Explorer (a folder icon; it opens your own folder, and every Explorer window joins its button), the browser and Media Player are pinned to begin with. Right-click a program in the Start menu, or a button on the taskbar, and choose
  "Pin to taskbar". A pinned program keeps its icon on the taskbar when it isn't running; click it
  to start it.
- **Buttons**: one icon per program by default, each window of a program joining its button (a
  click on a button with several windows lists them). Taskbar Properties has Windows 7's three
  choices: "Always combine, hide labels", "Combine when taskbar is full" and "Never combine".

**Connecting to networks.** The network icon in the notification area opens Windows 7's network
chooser: what you're connected to, the wired connection, and the wireless networks in range with
their signal and whether they need a key. Pick one, press Connect, type the key (hidden as you
type), and tick "Connect automatically" to have it join by itself next time; saved networks keep
the key derived from the password, never the password. It's also in Control Panel as "Connect to
a Network".

- **Wi-Fi**: the wireless stack does WPA2-Personal (the 802.11i 4-way handshake, group keys and
  their renewal), checked against the published test vectors. WEP, WPA3 and Enterprise networks
  are listed but can't be joined yet.
- **Try it in a VM**: VirtualBox and QEMU have no Wi-Fi to offer, so press F8 at startup and pick
  "Start with simulated Wi-Fi": a pretend adapter with a few networks (ApexNet's key is
  `apexos-wifi`) that runs the whole handshake. It doesn't reach the internet.
- **Intel Wi-Fi cards** (Wireless-AC 7260 through Wi-Fi 6E AX211 and Wi-Fi 7 BE200) are found and
  named in the chooser, along with whether the radio is switched off and whether the card's
  firmware is there: Intel's `iwlwifi-*.ucode` files from the linux-firmware collection, which
  ApexOS doesn't ship; copy the one the chooser names to `C:\ApexOS\Firmware`. Starting the
  card and joining networks through it is the next stage of the driver, which needs testing on
  the real hardware first, so for now use a cable on a real PC.

**Theme Creator** (ApexOS Ultimate, in Accessories) makes your own theme on top of Aero, Fluent,
Metro, Kid's Toy or Classic: its name, the window glass, taskbar and highlight colours (from a
palette or any hex colour), light or dark windows, the desktop picture or a plain colour, the
glass intensity and transparency, and which Start menu it brings, with a live preview. "Try It"
uses it right away; "Save As..." writes a `.apxtheme` file, ApexOS's own format, with the picture
inside so it travels on its own. Opening a `.apxtheme` file on any edition except Server asks to
install it: it goes to `C:\ApexOS\Themes`, appears in Personalize next to the themes of its
family, and can be picked with the THEME command too.

### Milestone 24

**Start menus for every family.** Each theme family now has the Start menu of the Windows it is
modelled on:

- **Classic** has the **Windows 9x Start menu**: a navy banner down the left side with "ApexOS" and
  the edition in white, and Programs, Documents, Settings and Find opening to the side as you point
  at them (Programs keeps going level after level), then Help, Run..., Log Off and Shut Down.
  The arrow keys, Enter and the underlined letters work as in Windows 95.
- **Metro** has a **Windows 10 Start menu**: the rail on the left (expand it with the menu button)
  with your account, Documents, Pictures, Settings and Power; the A-Z list of programs with letter
  headings and "Most used"; and live-tile groups in the theme's colour. Typing searches.
- **Fluent** has a **Windows 11 Start menu**, centred over the taskbar: the search box, Pinned apps,
  "All apps >", Recommended files, and your account and Power at the bottom.
- **Aero** and **Kid's Toy** keep their Windows 7-style menu.

Taskbar Properties has a new **Start menu** choice: the theme's own, or the Classic menu with any
theme.

**More depth for Kid's Toy and Classic.** Kid's Toy looks closer to Windows XP's Luna: a shiny
taskbar with a rim, a raised green Start button with a gloss and shadow, glassy task buttons, a
lighter notification area, and a Start menu with a shadow, a shining header and the orange line
under it. Classic looks closer to Windows 95/98: the pressed task button is drawn with the dithered
pattern, the notification area sits in a sunken well, and the open Start button gets the dotted
focus rectangle. The `theme` command in the Command Prompt switches theme by name or number.

**Control Panel** can be viewed **by Category** (Windows 7's six) or as **Large** or **Small icons**,
has a search box, and keeps its icons **centred** in the window, maximized or not.

**System Information** now looks like Windows 7's (msinfo32): System Summary with the computer's
maker and model and BIOS (from SMBIOS), Hardware Resources (I/O, IRQs, memory, PCI devices),
Components (display, sound, input, storage, network, USB) and Software Environment (system drivers,
running tasks, loaded modules, environment variables), with Find.

**Apex Paint**: a **Select** tool (move the selection by dragging or with the arrow keys, Cut, Copy,
Paste, Delete, Select All, **Crop**), a **Text** tool (four sizes, transparent or opaque),
**Rotate** right, left and 180°, and **Zoom** from 100% to 800% (View menu or Ctrl+PgUp/PgDn).

**Minesweeper**: **Custom...** fields (9-24 rows, 9-30 columns, up to (rows-1) x (columns-1) mines),
**Sound**, playing with the **keyboard** (arrows, Space or Enter to open, F to flag), and a clock
that stops while the window is minimized. Custom games don't count in the statistics.

**Solitaire**: an **Options** menu with Draw One or Three, **Standard, Vegas** (the deck costs $52, each
card home pays $5, three passes with Draw Three and one with Draw One) **or no scoring**, a **timed
game** (Standard scoring loses 2 points every 10 seconds and gains Windows' time bonus when you win),
and **six card backs**; **Hint** (H) shows the next move in gold, Undo goes back as many moves as you
like, and the options are kept.

**Apex Security** has an **Update** page (the definitions' version and what they hold, and a check
for newer ones: they come with each ApexOS release, as Apex Security works offline) and a
**History** page: every scan, every threat stopped, and everything quarantined, removed, allowed,
restored or deleted, kept in `C:\ApexOS\securitylog.txt`.

**Administrative Tools** adds **Services** (the drivers started at boot, whether each runs, failed or
was turned off and with which boot option, and the kernel's system threads) and **Performance
Monitor** (processor, memory, kernel pool, network and threads over the last 100 seconds, with the
last, average, minimum and maximum of each; freeze or clear the display).

**Fixes.** RetroArch no longer hangs the system: a sound thread that writes without waiting no
longer runs above the desktop, and a thread that keeps the processor busy at high priority is moved
back to normal. NTFS drives take any number of new files (the MFT grows). Ultimate's disc installs
Ultimate's own wallpaper.

### Milestone 23

**exFAT and NTFS.** Next to FAT12, FAT16 and FAT32, ApexOS now reads and writes the two file systems
of today's drives, on hard disks, SATA drives and USB drives alike:

- **exFAT**, the file system of USB drives and memory cards over 32 GB: big files (over 4 GB),
  long names, folders, and contiguous files kept contiguous, as Windows does.
- **NTFS**, the file system of Windows drives and most external hard disks. Everything can be read:
  fragmented and big files, sparse and compressed files, big folders. Writing (new files and
  folders, changing, renaming, moving and deleting them) is done with care: only when Windows left
  the drive clean. A drive from a Windows PC that was hibernated or uses **Fast Startup** stays
  read-only until Windows is shut down fully (hold Shift while clicking Shut down), as Linux does
  too. The MFT grows as files are added, as on Windows.
  Encrypted and compressed files aren't changed, and very big folders (thousands of files) can't
  take new files yet.
- **GPT disks** (most drives formatted since Windows 8) show their partitions, as do MBR disks
  with logical drives; a USB drive or memory card without a partition table works too.

Setup still installs ApexOS on a FAT32 drive C:.

**SATA (AHCI).** Hard disks, SSDs and DVD drives on a SATA controller in AHCI mode, the default of
every PC and laptop since about 2008 and of VirtualBox's SATA controller, now work like IDE ones:
Setup installs on them and ApexOS starts from them. There's no need to switch the firmware to IDE
mode anymore. (NVMe SSDs aren't supported yet.)

**USB keyboards and mice.** USB keyboards (with key repeat) and mice (with the wheel) work on every
USB controller ApexOS knows, including through USB hubs and wireless receivers. ApexOS also has a
**USB 3 (xHCI)** driver now, the only USB controller of PCs since about 2015, so USB drives,
keyboards and mice work on new PCs and in VirtualBox's "USB 3.0" setting.

**Rufus: ISO Image mode too.** Rufus can now write the ApexOS disc to a USB drive in either mode:
**ISO Image** mode (Rufus's recommended one: a FAT32 drive holding the disc's files, which can still
be used for other files) or **DD Image** mode (an exact copy). In ISO mode, Rufus recognizes the
disc and installs a boot record that starts ApexOS's USB loader, which finds the boot files on the
FAT32 drive. Either way the boot manager then reads ApexOS into memory, and ApexOS runs from that
copy whatever USB controller the PC has. The PC must start in legacy BIOS mode (CSM).

**NVIDIA and AMD graphics.** NVIDIA's and AMD's drivers (and the NVIDIA App and AMD Software that
install them) are made for Windows only, so they can't run on ApexOS. ApexOS drives these cards
through the Standard VGA driver, at the screen's own resolution, and now names them by family:
GeForce RTX 50, 40, 30 and 20 / GTX 16 Series, GTX 10, 900 and 600/700 Series; Radeon RX 9000,
7000, 6000 and 5000 Series, RX Vega, RX 400/500 Series and Radeon built-in graphics. Screen
Resolution says which driver runs and why. On a laptop with switchable graphics the screen is the
Intel (or AMD) chip's, and the second GPU is mentioned there too.

### Milestone 22

**The Welcome screen** has a picture of its own, like Windows 7's logon background: deep blue,
a fan of light rising over a glowing horizon, soft points of light. It is drawn at 2560 x 1600 and
cropped to the screen's shape before it is scaled, so 4:3, 16:10 and 16:9 screens are all filled
without stretching. The edition's name sits along the bottom, Windows 7-style.

**Boot screens by edition.** An installed ApexOS starts with a boot screen like Windows XP's: black,
the ApexOS logo with the edition's name, and three blocks gliding through a framed bar in the
edition's colour - Home green, Professional light blue, Workstation dark blue, Media Center teal,
Server grey, Ultimate gold. Then the screen cuts to black, and the Welcome screen fades in. (Setup
writes the edition into the boot files; Startup Repair keeps it.)

**Sounds.** ApexOS has its own startup sound, which no scheme changes (like Windows 7's; "Play
ApexOS Startup sound" still turns it off). The schemes now have **ApexOS Logon** and **ApexOS
Logoff** sounds, and **Exit ApexOS** is a different sound from Logoff. `shutdown /l` logs off.

**From Welcome to the desktop.** "Welcome" has a spinning ring while your settings load behind it,
then the screen melts into your wallpaper and the icons and taskbar fade in. Logging off fades the
desktop into "Logging off...".

**Several Computer windows.** Opening Computer, or a folder from the desktop, Start or Run, while
a Computer window is open opens another one, each with its own folder, history and view (up to
twelve). Ctrl+N opens the current folder in a new window, and folders have **Open in new window**.

**Apex Office editions.** Apex Office 2.0 comes in four editions, each on its own disc
(`ApexOffice-Personal.iso`, `-Professional`, `-Web`, `-Complete`). Setup asks for a product key
first, as Office 2010 does; each key belongs to one edition and one architecture
(`ProductKeys.txt`, keys O1-O16), and Setup offers that edition's programs. ApexOS Ultimate has
Apex Office Complete built in and needs no Office key.

**Games in full screen.** A full-screen game's frame now goes straight to the screen in one pass
(it used to be drawn twice), and full screen draws at most about an 854 x 480 picture, scaled up,
instead of 960 x 540 (Ctrl+Shift+R still switches to the screen's full resolution). ClassiCube's
music no longer skips: its music comes a second at a time, and the part that didn't fit in the
sound stream was being dropped; the stream holds three seconds now and the music waits for room.

**Edition wallpapers.** Every edition disc carries a wallpaper like Windows XP's logo background:
the ApexOS logo and the edition's name on a field in the edition's colour (the same colours as its
boot screen). It is in Desktop Background as the first picture.

**Login Screen or Login Box.** Control Panel has **Login Screen**: choose the Welcome screen
(account pictures) or **Login Box**, a plain background with a "Log On to ApexOS" box where you
type your user name and password, as in Windows 95 to 2000 (and XP with the Welcome screen off).
A preview shows the choice. It is the computer's setting, so it takes an administrator.

**Themes by edition.** Home, Professional, Media Center and Ultimate have every theme; Workstation
has Fluent (Light and Dark) and Classic; Server has Classic only. Setup and Personalize offer only
the edition's themes.

**The logo, theme by theme.** The ApexOS logo is drawn as a proper mark everywhere: the boot screens,
the wallpapers, Setup and the Start button. The Start button follows the theme: Metro a flat white
logo (Windows 10's style), Fluent a soft gradient logo (Windows 11's; black on Fluent Light and in
Setup), Classic a pixel-art logo with "Start" (Windows 95's), Aero a glass orb (Windows 7's), and
Kid's Toy a green "start" button (Windows XP's).

**Intel High Definition Audio.** A new sound driver for HD Audio: VirtualBox's "Intel HD Audio"
controller, QEMU's intel-hda, and the sound of real PCs and laptops since 2004 (Realtek, Conexant,
IDT and other codecs). It finds the codec's outputs (line out, speakers, headphones), powers up and
unmutes the path from each to its converter, and switches on laptop speaker amplifiers. When both
are present it is used instead of AC'97.

**Start from a USB drive.** Every ApexOS .iso is now a "hybrid" image. Write it to a USB drive with
Rufus, choosing **DD Image** mode when Rufus asks (or with balenaEtcher, or `dd`), and the PC starts
from it like the disc. The boot manager reads the whole image into memory first ("Starting ApexOS from the USB drive...", a few seconds to a minute) and
ApexOS uses that copy as its CD drive: you can try ApexOS or install it. That needs memory for the
image as well as for ApexOS (about 256 MB more than the .iso's size; the Ultimate disc is the
biggest). The PC must start in legacy BIOS mode (CSM, "Legacy boot"), not UEFI-only.

**Real PCs: Intel HD Graphics and other adapters.** ApexOS now has a **Standard VGA Graphics
Adapter** driver, like Windows' own: it draws to the VESA framebuffer the PC's video BIOS sets up,
so it works on Intel HD and GMA Graphics, AMD and NVIDIA alike, and Device Manager names the
adapter. On a real PC the boot manager reads the screen's own resolution from its EDID and starts
in it (1366 x 768, 1600 x 900, 1920 x 1080 ...), or in the biggest mode that fits when the video
BIOS doesn't offer it; in a virtual machine it starts at 1024 x 768 as before. The resolution can't
change while ApexOS runs on this driver.

**VirtualBox's display driver comes with Guest Additions.** The VirtualBox driver (VBoxSVGA and
VMSVGA through their SVGA registers, with 3D, any resolution and following the window; VBoxVGA
through its VBE registers) now runs only when Apex Guest Additions are installed. Without them, and
on real hardware, ApexOS uses the Standard VGA driver. After installing Guest Additions, restart
for the VirtualBox driver to start.

On a laptop, keep in mind: ApexOS reads hard disks through the IDE (ATA) interface, so to install
it, set the SATA mode to IDE/Compatibility/Legacy in the firmware setup if it offers it (AHCI disks
aren't seen yet); trying ApexOS from the USB drive works either way. A laptop's own keyboard and
touchpad work (they are PS/2 devices); USB keyboards and mice don't yet, because ApexOS's USB
driver takes the USB controllers over from the BIOS and has no keyboard or mouse support. (Milestone 23 adds SATA (AHCI) disks and USB keyboards and mice.)

**Fixes.** The boot screens no longer show a black band at the top on VirtualBox's VBoxSVGA and
VMSVGA adapters (entering SVGA mode, VirtualBox sets aside the first 512 KB of video memory; the
boot screen now draws the whole picture again). A program on a CD is checked against the disc in
the drive, so a new disc's SETUP.EXE runs instead of the last disc's, and a swapped disc mounts
at once.

### Milestone 21: Apex Office 2.0

**Apex Office in the style of Office 2010.** Every program has Office 2010's window: the
**Ribbon** (tabs of groups, large and small buttons, split buttons, galleries, dialog launchers,
contextual tabs such as Table Tools that appear when they apply, groups that fold into one button
when the window gets narrow, Ctrl+F1 to minimize it, Alt+F for File and Alt with a tab's letter to go to it),
**Backstage view** behind the colored File tab (Info, Recent, New with templates, Open, Save,
Save As, Help), the **Quick Access Toolbar** and **Super ToolTips**. Each program has its
own color, as in Office 2010.

**Fonts.** Seventeen new font families, all open source, stand in for Office's: Apex Body and
Apex Headings (for Calibri and Cambria, the theme fonts), Grotesk (Arial), Roman (Times New
Roman), Typewriter (Courier New), Oldstyle (Garamond), Geometric (Century Gothic), Book (Book
Antiqua), Gothic (Franklin Gothic), Baskerville, Code (Consolas), Modern (Tw Cen), Condensed
(Impact), Poster (Rockwell), Deco, Handwriting and Pixel. The font list shows each in its own
face, with the theme fonts first. Documents keep the Office name too (an .rtf from Apex Write
asks for Calibri, with Apex Body as the alternative), so they look right in Word. The fonts'
licenses are in `FONTS\LICENSES` on the disc.

| Program | Like | What it does |
|---|---|---|
| **Apex Write** | Word | Now with the Font list and sizes, Grow/Shrink, Change Case, highlight, the Styles gallery, page breaks, Find and Replace, Symbol and Word Count |
| **Apex Sheets** | Excel | Fonts per cell, the Number group, Insert Function, AutoSum, charts and sorting on the Ribbon; templates for budgets, expenses, sales and grades |
| **Apex Show** | PowerPoint | The Themes gallery (and the new Office theme), Arrange, Shapes, and From Beginning / From Current Slide |
| **Apex Publish** | Publisher | Pages of text boxes, shapes and pictures placed anywhere; the Page Navigation pane; portrait, landscape, postcard, business card and banner pages; templates for flyers, newsletters, business cards, certificates, signs and greeting cards; Save as Picture (.apub) |
| **Apex Notebook** | OneNote | Notebooks of sections of pages; click anywhere on a page and type; to-do check boxes, stars and bullets; search across every notebook; no Save button (.anb) |
| **Apex Base** | Access | Tables in Datasheet and Design views (AutoNumber, Text, Memo, Number, Currency, Date/Time, Yes/No), queries with criteria (`>100`, `Like "A*"`, `Between 1 And 9`, `Is Null`) in Design, Datasheet and SQL views, forms, reports with totals, sort and Filter by Selection, CSV import and export (.abase) |
| **Apex Mail** | Outlook | Mail (folders, the message list grouped by date, the Reading Pane, attachments), Calendar (day, week and month), Contacts (business cards) and Tasks; mail between this computer's accounts works at once, and IMAP and SMTP (over TLS on ports 993 and 465) bring Internet mail |
| **Apex Forms Designer** | InfoPath Designer | Forms from text boxes, number and date boxes, check boxes, option buttons, drop-down lists and repeating tables, each with a field, a default and Cannot Be Blank; themes; Preview and Quick Publish (.aform) |
| **Apex Forms Filler** | InfoPath Filler | Fills in published forms, checks them and submits them; filled-in forms are XML (.axml) |
| **Apex Workspace** | SharePoint Workspace | A copy of a shared folder you can work on offline; Sync brings the changes both ways (and keeps both copies when both sides changed a document); a Discussion board for each workspace |
| **Apex Pages** | FrontPage | Web sites of pages in Design, Split and Code views; headings, lists, bold, links, pictures, tables and link bars; site themes (style.css); Preview in Browser and Publish Site |

Office Setup has **Install Now** and **Customize** (pick the programs, the fonts and the
samples). The Apex Office disc works with ApexOS Milestone 13 and newer, on both
architectures; the product keys from Milestone 20 are the ones for Milestone 21 too.

### Milestone 20

**Two architectures, six editions, twelve discs.** ApexOS now comes in a 32-bit (x86) and a
64-bit (x86-64) version, each with one disc per edition. A disc takes only its own edition's
keys for its own architecture (`ProductKeys.txt`: keys 1-10 are x86, 11-20 are x86-64); any
other key - another edition's, the other architecture's, an older milestone's - is turned down
as incorrect.

| Edition | What it has |
|---|---|
| **Home** | Apex Browser, Paint, Photos, Media Player, the games, Notepad, Command Prompt, Apex Security |
| **Professional** | Home, plus Administrative Tools |
| **Workstation** | Professional, plus the SysAdmin Console and Apex Server Connect |
| **Server** | Server Manager and its roles, Administrative Tools, the SysAdmin tools |
| **Media Center** | Professional, plus **Apex Media Center**: a full-screen, ten-foot room for pictures, music and MPEG-1 videos, driven by the arrow keys and Enter |
| **Ultimate** | Home and Professional, Apex Media Center, and **Apex Office** and **Apex Games** built in: First Boot installs them from the disc |

**64-bit ApexOS** (`-x86-64` discs) runs in long mode: the boot manager loads a 64-bit kernel
(PE32+) and switches the processor over; the kernel, drivers, desktop and every built-in
program are 64-bit. It runs:

- **64-bit Windows programs** (PE32+), up to what Windows 11 programs expect: they see Windows 11
  (10.0.22631) on an AMD64 processor. x64 structured exception handling (unwind tables,
  `__try`/`__except`/`__finally`), C++ exceptions (Visual C++'s FH3 and FH4 tables) and
  thread-local storage work; `crypt32`, `imm32`, `wintrust`, `sensapi`, `bcrypt` and the
  like answer the way Windows does when what they're for isn't there. Notepad++ (x64) runs.
- **32-bit Windows programs** through **WoW64**, as on Windows: a 32-bit copy of the Win32
  subsystem (`W32WOW.DLL`) runs in the processor's compatibility mode and calls into the 64-bit
  kernel through thunks; programs see a 32-bit Windows XP and `IsWow64Process` says TRUE.
- **32-bit POSIX programs** (ClassiCube, RetroArch and its cores, UZDoom) in compatibility mode:
  their system calls and their calls into ApexOS go through small 32-bit stubs into the 64-bit
  kernel. The Apex Games disc is the same for both architectures.
- **64-bit Apex programs**: Apex Office, Apex Guest Additions and the Setups are built for each.

**One program disc for both.** The Apex Guest Additions, Apex Office and Apex Games discs carry
**`Setup-x86.exe`** (for 32-bit ApexOS) and **`Setup-x86-64.exe`** (for 64-bit), each installing
its own build (`GA` and `GA64`, `OFFICE` and `OFFICE64`). The Guest Additions now come in 64-bit
too. The discs have Joliet names, so long file names show as they are.

#### Milestone 20 fixes

- **RetroArch stop 0x50 (PAGE_FAULT_IN_NONPAGED_AREA, EIP 0, IRQL 2)** when loading a game: a
  POSIX thread that ended told `pthread_join` it was done while still running on its own stack,
  which the program then freed; and the futex wait list was walked with interrupts off, which
  `KeSetEvent` turns back on (so another thread could leave, and its stack be freed, mid-walk).
  Threads now end on their kernel stack, and the list is kept at DISPATCH_LEVEL.
- Apex Security no longer calls Notepad++ (or anything with HTML keyword lists) a keygen.

### Milestone 19

**Apex Browser lays out modern pages.** Most of today's sites are built from flexbox and grid
containers and positioned boxes, which Apex Browser used to flatten into a column (and hide,
for anything positioned). Its layout engine now handles them the way browsers do:

- **Flexbox**: rows and columns (and their reverses), wrapping, `flex-grow`/`flex-shrink`/
  `flex-basis` and the `flex` shorthand (with each item's min-content size as its floor),
  `justify-content` (start, end, center, space-between/around/evenly), `align-items` and
  `align-self` (stretch, start, end, center), `gap`, `order` and `margin: auto` (a navigation
  bar pushed to the right). Loose text in a container becomes an item of its own.
- **CSS grid**: `grid-template-columns` with pixels, percentages, `fr`, `auto`, `minmax()` and
  `repeat()` (including `repeat(auto-fill, minmax(200px, 1fr))` card galleries), `gap`, and
  `grid-column` (`span 2`, `1 / -1`, `2 / 4`); items are placed row by row.
- **Positioning**: `position: relative` (moved by `top`/`left`), `absolute` (against the nearest
  positioned ancestor, with `top`/`right`/`bottom`/`left`, stretched between two sides, or
  left where it would have been), `fixed` (against the window, as the page looks at the top)
  and `sticky` (laid out in place), plus `transform: translate()` - so badges, overlays and
  centred pop-ups land where they should. Screen-reader-only text (1-pixel boxes, `clip`,
  `clip-path: inset(50%)`) stays hidden.
- `box-sizing: border-box`, `min-height`/`max-height`, `overflow: hidden` (what doesn't fit is
  cut off), `border-radius`, and pictures from `srcset`, `data-srcset` and `<picture>`.

The engine underneath is still Duktape (ECMAScript 5.1), so pages built entirely by modern
JavaScript bundles - YouTube among them - still don't come up; see Known limits.

**CDs.** Swapping the disc in the drive (in VirtualBox, choosing another ISO) used to leave the
old disc's files on show until a restart: the CD file system and the disk cache kept what they
had read. Opening anything on a CD now asks the drive whether the disc changed (a TEST UNIT
READY, at most four times a second); a new disc drops the old file system and cached sectors,
and is mounted afresh. The drive remembers a change even when the reply came during a read.

**Setup** always starts from the defaults - the Fluent theme at 1024 x 768 with Setup's own
background - instead of picking up the theme and resolution of an ApexOS already on the disk.
**Following the VirtualBox window's size** now needs Apex Guest Additions, like Windows; until
they're installed, the resolution stays where you put it (Display still lists every resolution).

**Also:** twenty new account pictures (photos, 128 x 128) in Setup, First Boot and User
Accounts; a scroll bar in All Programs (arrows, page clicks, a draggable box and the mouse
wheel) once the folders don't fit; a selection rectangle in Computer can start beside an icon
or on the empty part of a row in Details, as in Windows (a click there still selects the row);
the strip just under each window is shaded like the rest of its shadow.

#### Milestone 19 fixes

- **Properties for files, folders and shortcuts** (right-click > Properties, or Alt+Enter in
  Computer): the name (rename it there), type, what opens it, location, size and size on disk
  (a folder's contents counted), created/modified/accessed, and the Read-only and Hidden
  attributes. Shortcuts get a **Shortcut** tab: change the target, Open File Location, and
  **Change Icon** - pick from ApexOS's own icons, saved in the shortcut as `Icon=`.
- **3D Pinball's game files come with ApexOS** (`\APEX\PINBALL`, installed with Games), so
  Pinball starts without a data disc.
- **Apex Security and Administrative Tools** show in the Start menu again (System Tools): they
  were tied to Setup choices that don't exist, so installed systems hid them.
- **3D acceleration in VirtualBox**: the adapter fills in its 3D version a moment after ApexOS
  configures it, and ApexOS read it too soon, so "VirtualBox doesn't offer 3D" came up with 3D
  turned on. It now waits for the host, and looks again when you tick the box; a failed
  self-test says what the host drew.
- **UZDoom has sound**: built without OpenAL, its sound back end defaulted to "null" (and saved
  that), so it never used the ApexOS mixer. The screen wipe (melt, burn, crossfade) is no
  longer upside down: ApexOS's copies of the screen are top-down, not OpenGL's bottom-up.
- **ClassiCube**: with VSync on, frames are paced to 60 a second on the system clock instead of
  drawn as fast as possible (which made motion uneven and starved the sound); the AC'97 driver
  keeps 128 ms queued instead of 85 ms, so a late wake-up doesn't crackle.
- The Eco theme is on screen in Personalize (six Aero themes: two rows of three); Setup's
  background no longer shows the milestone and build.

### Milestone 18

**Setup and First Boot.** Starting from the disc now shows Setup's own boot screen ("ApexOS Setup
is loading files..." with a progress bar), while an installed ApexOS keeps the spark animation.
Setup itself asks only for the product key, the license, where to install and what; the first
time the installed system starts, the **First Boot** screen ("ApexOS is getting ready for first
use") leads into **Set Up ApexOS**: a welcome page, your **account** (user name, password, picture,
computer name), your **theme** and background, your **network** (the connection's state, *Check
again*, and whether this is a home, work or public network), and a Windows Vista-style **Thank
you** page. *Start* signs you in.

**Looks.** Windows cast a soft, wider shadow (darker under the active window). The Aero taskbar
has a gloss over its top half, a shaded bottom and a bright edge; the active taskbar button glows
in the theme's colour from below (Windows 7's colour hot-track); the start orb has a halo that
brightens when you point at it and presses in while the Start menu is open. Every theme has a new
wallpaper (pictures in `assets/wallpapers`, shown cropped to fill the screen), and there's a new
Aero theme, **Eco**: green glass over a green world of leaves and white birds.

**Windows 10-era programs.** Programs built with Visual C++ 2015 to 2022 import the Universal CRT
(`ucrtbase.dll` and the `api-ms-win-crt-*` sets) and `vcruntime140.dll` instead of `msvcrt.dll`.
ApexOS now has them: the UCRT's startup (`_initialize_onexit_table`, `_configure_narrow_argv`,
`_get_initial_narrow_environment`, `_seh_filter_exe` and the rest), its stdio
(`__stdio_common_vfprintf`, `vsprintf`, `vsprintf_s`, `vsscanf`... with the C99 `snprintf`
option), C99 maths (`roundf`, `cbrt`, `fmax`, `_dclass`, `tgamma`...), and vcruntime140's
`_except_handler4_common` (the EH4 `__try`/`__except` frames every `/GS` program has),
`__std_exception_copy`, `__std_type_info_name` and `__std_terminate`. kernel32 gained the Vista to
Windows 10 calls such programs make (`InitOnceBeginInitialize`, `SleepConditionVariableSRW`,
`CreateMutexExW`, `WaitOnAddress`, the thread pool's work items, `GetFileInformationByHandleEx`,
`GetFinalPathNameByHandleW`, `CreateFile2`, "not a packaged app"...), user32 the per-monitor DPI
calls (ApexOS is 96 DPI), and there are `uxtheme`, `dwmapi` (no composition: programs draw their
classic look) and `shcore`. A program that imports something ApexOS doesn't have now names it in
the log. `tests/win32/ucrt` is a program built the way Visual C++ 2015+ builds them (it imports only
the UCRT sets, vcruntime140 and kernel32): all 35 of its checks pass, C++ exceptions and an EH4
frame included. Also fixed: `exp()` and `pow()` in msvcrt were wrong for about half their inputs.

**Fixed.** Installing Apex Office (or anything from the Milestone 13 SDK) on Milestone 17 stopped
ApexOS with `PAGE_FAULT_IN_NONPAGED_AREA`: Milestone 17 had added a field to the structure installers
pass to `ShInstallProduct`, so older installers' lists were read wrongly. The structure is back as
it was, and the new field has its own call (`ShInstallProductEx`).

### Windows programs (Milestone 17)

ApexOS runs classic 32-bit Windows programs: double-click an `.exe` in Computer, type its path in
Run, or run an installer, which puts the program in the Start menu like any other.

- **The Win32 subsystem** (`apexwin/w32/`) loads the `.exe` where it was linked, with its own DLLs
  next to it, and binds every import to ApexOS's own **kernel32, user32, gdi32, advapi32,
  comctl32, comdlg32, shell32, ole32/oleaut32, msvcrt, winmm, ws2_32/wsock32, msacm32, version,
  msimg32** and a few more (about 2,800 functions). A function a program needs and ApexOS
  doesn't have is named in the error, instead of the program just failing.
- **Each program has its own memory**: its own 2 GB address space, so two programs linked at the
  same address run side by side (a console test and a C++ test both at 0x400000, for example).
  Messages that carry text between programs are copied across.
- Windows, dialogs, menus, the common controls (buttons, lists, list and tree views, toolbars,
  status bars, tabs, progress bars, trackbars...), GDI drawing and bitmaps, fonts, the clipboard,
  timers, the Open/Save/Colour/Font dialogs, `.ini` files, and a registry (kept in
  `C:\ApexOS\registry.dat`).
  Programs without a caption (skinned players and the like) draw all of themselves.
- **Console programs** get a console window. The C runtime (msvcrt) includes `printf`/`scanf`,
  files, `setjmp`, maths, and C++ exceptions (thrown and caught across frames).
- **Sound**: `waveOut` plays through ApexOS's mixer (any rate, 8 or 16 bits, mono or stereo),
  with all four ways a program can be told a buffer is done. The ACM converts PCM;
  DirectSound reports no device, so programs fall back to `waveOut`.
- **Winsock**: TCP connections (blocking, non-blocking, `select`, `WSAAsyncSelect`,
  `WSAEventSelect`), name lookups and `getaddrinfo`. No UDP or listening sockets yet.
- An exception a program doesn't handle ends that program ("has stopped working"), not ApexOS.

The tests in `tests/win32/` (a GUI program, a common-controls test, a C runtime test and a C++
exceptions test) are built with `tools/w32cc.py`.

### Computer, the desktop and shortcuts (Milestone 17)

**Computer** (Apex Explorer) is laid out like Windows' File Explorer:

- The navigation pane lists **Quick access** (your **Desktop**, **Downloads**, **Documents**,
  **Music**, **Pictures** and **Videos** folders, in `C:\Users\<you>`, made when you first need
  them) and then **Computer** with every drive. Computer itself shows the six folders as tiles above
  the drives.
- Folders show **large icons on a grid** (each user folder has its own icon), or **Details** (name,
  date, type and size): the button on the toolbar or right-click > View switches. Right-click >
  Sort by sorts by name, date, type or size.
- **Selecting several items**: Ctrl+click, Shift+click, Ctrl+A, or drag a rectangle from empty space.
  Cut, Copy, Delete and dragging work on all of them.
- **Drag and drop, like Windows**: drag items onto a folder, a folder in the navigation pane, a drive,
  the desktop, a folder on the desktop or the Garbage Bin. On the same drive they move; to another
  drive they're copied. Hold **Ctrl** to copy or **Shift** to move. A label under the pointer says
  what will happen ("Move to Documents"). Dropping on the Garbage Bin asks first.

The **desktop** keeps its icons on a grid wherever you put them: drag an icon (or several) to a new
place and it snaps to the nearest cell, and the places are remembered (`DesktopLayout.ini` in your
profile). Right-click > View > **Auto arrange icons** lines them up again, as does Sort by. Select
with a rectangle, Ctrl+click or Shift+click; drag files from the desktop into folders and back.

**Shortcuts**: installing a program (Apex Office, Apex Games, ...) puts a shortcut to each of its
programs on the desktop, with the little arrow. Right-click a program in the Start menu > **Create
shortcut on desktop** makes one for any program, and right-clicking an `.exe` in Computer offers the
same. Programs installed before shortcuts existed (or before you had an account) get theirs the first
time you sign in, once: a shortcut you delete stays deleted. Double-click a shortcut to start the
program; uninstalling the program removes its shortcuts.
ApexOS shortcuts are small `.lnk` text files (`Target=` is what Run would take).

### Apex Guest Additions (Milestone 17)

Not everyone runs ApexOS in VirtualBox, so the Guest Additions come on a disc of their own,
**`ApexGuestAdditions.iso`**, like Apex Office and Apex Games. In VirtualBox, put it in the VM's
optical drive (**Devices → Optical Drives**), then run `D:\SETUP.EXE` (use your CD drive's
letter) as an administrator. They start at once, and with ApexOS from then on; Programs and
Features (or Setup again) removes them. Open **Apex Guest Additions** from the Start menu to see
what's on.

- **Shared clipboard**: text copied on your computer pastes in ApexOS, and the other way round.
  Turn it on in the VM's settings (**General → Advanced → Shared Clipboard: Bidirectional**).
- **Shared folders**: add one in the VM's settings (**Shared Folders**, with **Auto-mount**); it
  appears in Computer as a drive from E: on, like `Name (\\vboxsvr) (E:)`, readable and writable.
- **Drag and drop**: set **General → Advanced → Drag'n'Drop: Host To Guest** (or Bidirectional),
  then drag files or folders from your computer onto the VM's window. They land in the folder
  window under the pointer, or on the desktop. Dragged text goes to the clipboard. Apex Security
  checks each file that arrives.

Mouse integration and screen auto-resize (Milestone 16) are part of ApexOS itself and need no
disc. The Guest Additions are an Apex program (`ga/`) that ApexOS starts at boot: installed
programs can now be marked to start with ApexOS, like a Windows service.

These were developed against an emulation of VirtualBox's guest device (the HGCM protocol the real
Guest Additions use); real VirtualBox may still show differences.

### Administrative Tools (Milestone 17)

In Control Panel (and the Start menu: `diskmgmt.msc`, `eventvwr.exe` in Run):

- **Disk Management**: every volume (type, file system, status, capacity, free space) and every
  disk drawn as a bar of its partitions and free space. Select a block to create a partition in
  free space (formatted FAT32), format, delete, mark active, or initialize a blank disk. The
  system drive is protected, and changes need an administrator.
- **Event Viewer**: the System log. Every line the kernel, drivers and programs report becomes an
  event with a time, a source, an ID and a level (Information, Warning, Error). Filter by level,
  read one, save the log as text, or clear it.
- **Network Utilities**: the adapter, MAC and IP addresses, DNS servers and traffic, with **Ping**,
  **Look Up Name**, **Check Port** (`host:port`) and **Renew Address**.
- **System**: the operating system, processor, memory and kernel pool, uptime and devices, with
  maintenance jobs: clean temporary files, flush disk caches, Task Manager, Command Prompt,
  restart or shut down.

### Apex Security (Milestone 17)

ApexOS's antivirus, in Control Panel and the Start menu:

- **Real-time protection** checks every Windows program before it starts, and every file dragged
  in from the host. A threat is blocked and moved to quarantine, with a notification.
  Potentially unwanted programs (key generators and cracks) are reported and allowed.
- **Quick scan** (where programs, downloads and temporary files live), **Full scan** (every hard
  disk and removable drive) and **Custom scan** (any folder, including a shared folder).
- **Detection**: signatures of well-known malware (Blaster, Mydoom, LoveLetter, Melissa, CIH,
  Netsky, WannaCry), destructive batch scripts, script downloaders, and the
  [EICAR test file](https://www.eicar.org/download-anti-malware-testfile/) (save its 68
  characters as `EICAR.COM` to try it). Heuristics catch a program dressed up as a document
  (`holiday.jpg.exe`, or a program renamed `.jpg`) and `autorun.inf` worms.
- **Threats** lists what was found: quarantine, remove, or allow (allowed items become
  exclusions). **Quarantine** keeps files scrambled in `C:\ApexOS\Quarantine`, to restore or
  delete. **Settings**: real-time protection, unwanted-program reports, exclusions.

The definitions are made by `tools/mksecdefs.py`, and are stored scrambled so the ApexOS disc
never contains the patterns themselves.

### JavaScript in Apex Browser (Milestone 17)

Apex Browser runs the scripts in web pages, with the [Duktape](https://duktape.org/) engine
(ECMAScript 5.1 and parts of 2015): inline and external `<script>`s, `document.write`, the DOM
(finding, creating, changing and removing elements, `innerHTML`, `textContent`, attributes,
`style` and `className`), `querySelector`/`querySelectorAll`, click, submit and input events,
`setTimeout`/`setInterval`, `alert`, `location`, `localStorage` (kept while the page is open), and
`console.log` to the debug log. A script that runs longer than 4 seconds is stopped. **CSS tables**
are laid out too (`<table>` and `display: table`, with column widths, `colspan` and borders).

### Smooth games (Milestone 16)

Milestone 14's games could run in slow motion with laggy, crackling sound. The causes and fixes:

- **The clock lost time.** ApexOS counted timer interrupts (1000 a second) to tell the time, and a
  virtual machine under load delivers some of them late or merges them: a test VM lost 7% of them
  when idle, and during a busy 170 seconds only 54% arrived, so the clock ran at half speed. Every game times itself with that clock, so the
  whole game slowed down with it. The clock now follows the ACPI **PM timer**, a 3.58 MHz counter
  that keeps counting whatever happens to the interrupts; each timer interrupt catches the clock
  up, and programs read the time from it to a fraction of a microsecond. (`/NOPMTIMER` in the boot
  options goes back to counting interrupts.) 30, 60 and 120 seconds after starting, the debug
  log notes the clock against the interrupts that arrived.
- **Drawing to the screen was slow.** The frame buffer is now mapped **write-combined** (through
  the processor's PAT), so a frame goes to video memory in bursts instead of one slow write per
  pixel. (`/NOPAT` turns it off.)
- **Sound threads waited behind the game.** A thread that feeds a sound stream now runs above
  ordinary program threads (like Windows' multimedia scheduler), threads get a short priority
  boost when what they waited for happens (like NT), and a busy thread gives up the processor
  after 10 ms instead of 20.
- **Crackle.** The Sound Blaster 16 plays from four blocks (about 70 ms mixed ahead) instead of
  two, the AC'97 keeps 85 ms ahead, and a stream that runs dry fades out instead of dropping to
  silence in one step (the click of an underrun). Underruns are counted in the debug log.

#### VMSVGA, VBoxSVGA and 3D acceleration

ApexOS drives VirtualBox's **VMSVGA** and **VBoxSVGA** graphics controllers (the VMware SVGA II
interface) as well as the older VBoxVGA:

- **Any resolution**, and with **View → Auto-resize Guest Display** on, the screen follows the
  size of the VirtualBox window (ApexOS reports the graphics capability to the VMM device and
  picks up VirtualBox's size hints). **Screen Resolution → Follow the size of the VirtualBox
  window** turns this off.
- **The adapter draws the mouse pointer**, so it never flickers or lags behind the desktop.
- Only what changed on the screen is sent to VirtualBox each frame.

**Windows 7-style animations**: windows grow in and fade up when they open, shrink and fade when
they close, and fly into their taskbar button when minimized (and back out when restored). Hold
**Shift** for slow motion, like Windows Vista. **Screen Resolution → Effects** turns them off.

**3D acceleration (experimental)**: with VMSVGA or VBoxSVGA and **Enable 3D Acceleration** ticked
in the VM's Display settings, tick **Use the graphics card for the desktop** in Screen
Resolution. The desktop is then shown through VirtualBox's 3D renderer (SVGA3D) on your PC's
graphics card, and window animations are drawn by it: a copy and one alpha-blended, filtered
quad a frame. Before switching on, ApexOS draws a test pattern with the same commands and reads
it back; if VirtualBox draws anything else, the desktop stays 2D and the reason is shown under
the checkbox. Like a resolution change, it asks whether to keep it and goes back after 15 seconds
without an answer. `/NO3D` in the boot options (or Safe Mode) keeps it off; `/NOSVGA` keeps the
adapter in plain VBE mode. This path was tested against a reference implementation of the
commands, not on VirtualBox itself, so treat it as experimental. The Aero glass is still drawn
by the processor and blurs the wallpaper behind it, not the windows (as in Milestone 3).

**Ctrl+Shift+F** in a game window shows its frame rate: frames shown a second, and how many the
game drew.

#### QEMU: virtio-gpu and VirGL 3D

ApexOS also drives QEMU's paravirtual display, **virtio-gpu** (`-device virtio-vga`, and
`-device virtio-vga-gl` for 3D). It works like VMSVGA: any resolution, the screen follows the
size of the QEMU window, QEMU draws the mouse pointer, and only what changed is sent. The screen
lives in ordinary memory, so drawing it is as fast as the processor.

With `virtio-vga-gl` and an OpenGL display (`-display sdl,gl=es` or `gtk,gl=on`), QEMU offers
**VirGL**: Gallium3D commands that QEMU's virglrenderer runs on your graphics card (on Windows
through ANGLE and Direct3D). Tick **Use the graphics card for the desktop** in Screen Resolution
and the desktop becomes a 3D resource; window animations are a GPU copy and one textured,
alpha-blended quad (two small TGSI shaders). Before switching on, ApexOS draws a test pattern and
reads it back, and also works out whether the host renders upside down; if anything comes back
wrong the desktop stays 2D and the reason is shown under the checkbox. `/NOVIRTIOGPU` keeps the
adapter in VBE mode, `/NO3D` keeps VirGL off. Like the VirtualBox path this was tested against a
reference implementation of the commands, so it's experimental.

**Running ApexOS in QEMU on Windows 10/11:**

1. Install [MSYS2](https://www.msys2.org), open the **MSYS2 UCRT64** shell and run
   `pacman -Syu`, then `pacman -S mingw-w64-ucrt-x86_64-qemu`. (MSYS2's QEMU is built with
   virglrenderer and SDL; the installers from qemu.weilnetz.de have no VirGL, so they give 2D only.)
2. Optional, for speed: **Windows Features → Windows Hypervisor Platform** on, then restart
   (this is WHPX; with it on, VirtualBox also runs on top of Hyper-V and gets slower).
3. Make a disk: `qemu-img create -f qcow2 apexos.qcow2 2G`
4. Start from the disc (one line):

   ```
   qemu-system-x86_64 -machine pc -m 512 -accel whpx,kernel-irqchip=off -accel tcg
     -drive file=apexos.qcow2,if=ide,format=qcow2 -cdrom ApexOS-M16.iso -boot d
     -vga none -device virtio-vga-gl -display sdl,gl=es
     -audiodev dsound,id=snd -device AC97,audiodev=snd -nic user,model=e1000 -rtc base=localtime
   ```

   After installing, start the same way without `-cdrom ApexOS-M16.iso -boot d`.
5. Click in the window to give ApexOS the mouse; **Ctrl+Alt+G** gives it back.

Why these: `-machine pc` gives the IDE controller (`q35`, with SATA/AHCI, works too); `-vga none` stops QEMU from adding a second, standard VGA; AC'97 and the Intel
PRO/1000 (e1000) are the sound and network cards ApexOS supports; the second `-accel tcg` is the
fallback when WHPX isn't on. If QEMU says the GL display can't start or the window shows "Display
output is not active" (a known problem with some Windows builds of QEMU and virglrenderer), use
`-device virtio-vga -display sdl` instead: everything but the 3D desktop still works.

For the best results in VirtualBox: **System → Acceleration**: VT-x/AMD-V and Nested Paging on;
**Audio**: Intel ICH AC'97 (ApexOS has no HD Audio driver; SoundBlaster 16 works too);
**Display**: VMSVGA or VBoxSVGA, 64 MB or more of video memory, 3D Acceleration if you want
to try the 3D desktop; and 512 MB or more of memory. ApexOS uses one
processor, so more than one doesn't help yet.

### 3D and games (Milestone 14)

- **Apex GL** is ApexOS's OpenGL: the fixed-function pipeline of OpenGL 1.5 (vertex arrays and
  buffers, matrices, textures, fog, alpha test, blending, depth), drawn by the CPU. VirtualBox's
  3D acceleration isn't used; the pictures are drawn by the processor, which is plenty for
  ClassiCube.
- **Ported programs**: programs written for Linux are built against musl and run by ApexOS's
  POSIX subsystem (files, threads, sockets, time). They get game windows (full screen, mouse
  capture for mouse look) and sound.
- **The Apex Games disc** (`ApexGames.iso`): start the installed ApexOS, insert the disc, run
  `D:\SETUP.EXE`. **ClassiCube** goes in `C:\Program Files\ClassiCube` and on the Start menu.
  On its first start it offers to download Minecraft Classic's textures and sounds (19.6 MB);
  without the Internet, say No and it plays with ClassiCube's own, which are on the disc. Its
  worlds and settings are in `C:\Users\<you>\ClassiCube`.
- **RetroArch** (also on the Games disc) plays NES, SNES, Game Boy / Color / Advance, Genesis /
  Master System / Game Gear / Sega CD and PlayStation games with five emulator cores (FCEUmm,
  Snes9x 2005, mGBA, Genesis Plus GX, PCSX ReARMed). No games come with it: bring your own game
  files (on a floppy, a USB drive, a CD or drive C:) and choose **Load Content**; RetroArch picks
  the core. Keys: arrows, Z/X = B/A, A/S = Y/X, Q/W = L/R, Enter = Start, Right Shift = Select,
  **F1** = menu, F2/F4 = save/load state, Esc twice = quit. Saves and settings are in
  `C:\Users\<you>\RetroArch`; PlayStation and Sega CD BIOS files go in its `system` folder.
  From the Run box: `"C:\Program Files\RetroArch\RetroArch.exe" -L "C:\Program Files\RetroArch\cores\fceumm_libretro.so" A:\GAME.NES`.
  The emulators run on the processor alone, so the PlayStation needs a fast computer.
- **UZDoom** (on the Games disc too) plays Doom, Doom II, Final Doom, Heretic, Hexen, Strife,
  Chex Quest, Freedoom and their mods. No game comes with it: copy your game files
  (`DOOM.WAD`, `DOOM2.WAD`, `freedoom1.wad`...) to `C:\Users\<you>\UZDoom` (or its `wads`
  folder, or next to `UZDoom.exe`); with more than one, UZDoom asks which to play.
  Double-clicking a `.wad` file plays it. It runs UZDoom's software renderer in true colour
  (there is no OpenGL 3 or Vulkan on ApexOS), mixes its sound itself, and keeps its settings,
  saved games and screenshots in `C:\Users\<you>\UZDoom`. Give the virtual machine at least
  **512 MB** of memory for it.
- A program that crashes now ends with "*program* has stopped working" instead of stopping
  ApexOS.
- When a game has captured the mouse, **Ctrl+Alt** (or the Windows key) lets it go.

### Programs and Apex Office (Milestone 13)

Like Microsoft Office on Windows, Apex Office isn't part of ApexOS: it comes on its own disc,
`ApexOffice.iso`, and installs like any other program.

1. Start ApexOS **from the hard disk** (install it first; Office can't be installed on the live
   CD, which has no drive C:).
2. In VirtualBox, **Devices → Optical Drives** → choose `ApexOffice.iso`.
3. Open **Computer**, double-click the **APEX_OFFICE** disc, then **SETUP.EXE** (or press
   **Windows+R** and type `D:\SETUP.EXE`). Setup asks which programs you want and whether to put
   sample documents in Documents, then copies everything to `C:\Program Files\Apex Office`.
   You need to be an administrator (User Account Control asks otherwise).

What you get (Start menu → All Programs → **Apex Office**):

- **Apex Write**, a word processor: fonts (Apex Sans, Serif and Mono), sizes, bold, italic,
  underline, strikethrough, colours and highlighting; left, centred and right-aligned paragraphs,
  bullets, numbering and indents; quick styles (Title, Heading 1 and 2, Quote); pages laid out
  as on paper; undo and redo, Find. Opens and saves **Rich Text (.rtf)**, which WordPad and
  Word read too, and plain text.
- **Apex Sheets**, a spreadsheet: formulas with `+ - * / ^ &`, comparisons, cell references
  (`A1`, `$A$1`, `A1:B9`) and about forty functions (`SUM`, `AVERAGE`, `IF`, `IFERROR`,
  `COUNTIF`, `SUMIF`, `ROUND`, `MEDIAN`, `LEFT`/`MID`/`RIGHT`, `CONCAT` and more); number, currency and
  percent formats; bold, colours and borders; AutoSum, sorting, fill down (Ctrl+D), column
  resizing, and column, line and pie charts. Saves `.asx` workbooks (formats and charts
  included) and reads and writes `.csv`.
- **Apex Show**, presentations: 16:9 slides with layouts (Title, Title and Content, Section,
  Two Content, Title Only, Blank) and six themes; text boxes with bullets, rectangles, rounded
  rectangles and ovals, pictures (PNG, JPEG, GIF, BMP); move and resize with the mouse; a slide
  sorter at the side; **F5** shows the slides full screen with fades between them (arrow keys,
  Space or a click to move on, Esc to stop). Saves `.ashow` files with the pictures inside, and
  any slide as a PNG.

Double-clicking an `.rtf`, `.asx`, `.csv` or `.ashow` file opens the right program. To remove
Apex Office, use **Control Panel → Programs and Features** (Run `appwiz.cpl`), or run Setup
again and choose Remove.

**For programmers**: an ApexOS program is a 32-bit PE `.EXE` that imports from `APEXOS.DLL`,
the kernel's export table (generated from the kernel headers by `tools/mkexports.py`). The
loader (`kernel/ldr/ldr.c`) maps it, applies relocations, binds its imports and calls
`ProgramMain` every time it's launched (`sdk/apexprog.h`). The Office programs in `office/`
are built that way; if a program needs something the running ApexOS doesn't have, it says so
instead of starting.

### Network and Apex Browser (Milestone 12)

- **Apex Browser** (Start menu, or Run `iexplore`, `browser` or a web address) is ApexOS's own
  web browser, written for it from scratch: an HTML parser, CSS (selectors, cascade,
  `@media`, custom properties), a layout engine (blocks, lines, floats, tables, lists) and
  painting with real fonts (Inter, DejaVu Serif and DejaVu Sans Mono).
  - Back, Forward, Refresh/Stop and Home; the address bar searches with DuckDuckGo when what you
    type isn't an address. **Alt+Left/Right**, **F5**, **Ctrl+L** (or F4) and **Esc** work.
  - Links (the status bar shows where they go), pictures (PNG, JPEG, GIF, BMP), forms: text
    boxes, text areas, check boxes, radio buttons, lists and buttons, sent with GET or POST.
  - `https://` sites over TLS 1.2, checked against Mozilla's list of certificate authorities. The
    status bar says **Secure (TLS)** on those.
  - It opens `.html` files from Computer, and `file:///C:/...` addresses.
  - The start page has links to sites that work well without JavaScript: FrogFind, Wikipedia,
    68k.news, CNN Lite, NPR Text, Hacker News and others.
- **Network** (Control Panel, Run `ncpa.cpl`, or click the network icon by the clock) shows the
  adapter, whether the cable is connected, and the address DHCP gave this computer. **Renew
  address** asks for a new one, **Test connection** checks that the Internet can be reached.
- Command Prompt: `ipconfig` (`/all`, `/renew`), `ping`, `nslookup` and `curl` (`-I` for the
  headers only, `-i` to include them).
- Drivers for AMD PCnet (VirtualBox's default), Intel PRO/1000 (e1000) and Realtek RTL8029
  (NE2000). The F8 options can turn networking off.

### Pictures, music and drives (Milestone 11)

- **3D Pinball for Windows - Space Cadet** (Games, or Run `pinball`) replaces Apex Pinball. It
  is the real game: the decompiled source from
  [k4zmu2a/SpaceCadetPinball](https://github.com/k4zmu2a/SpaceCadetPinball), ported to ApexOS
  (C++ in the kernel's desktop thread, with small stand-ins for SDL and its own MIDI
  synthesizer for the music). Keys: **Z** and **/** flippers, hold **Space** for the plunger,
  **X**, **.** and **Up** to bump the table, **F2** new game, **F3** pause, **F5** sounds,
  **F6** music. High scores and options are kept per user in `Pinball.ini`.
  - The game's pictures, sounds and music are Microsoft's and **don't come with ApexOS**. Copy
    the Pinball folder of Windows XP (`C:\Program Files\Windows NT\Pinball`: `PINBALL.DAT`,
    `PINBALL.MID` and the `SOUND*.WAV` files) to a CD image, USB drive or floppies, or straight
    to the same folder on C:. Pinball looks for them in `X:\Program Files\Windows NT\Pinball`,
    `X:\Pinball` and `X:\` on every drive, and copies them to C: the first time it finds them
    somewhere else. Full Tilt! Pinball's `CADET.DAT` works too.
  - `python3 tools/mkiso.py <folder> - Pinball-Data.iso` makes a data CD image from a folder
    (put the files in a `PINBALL` subfolder).

- **Photos** (start menu, or double-click any picture): a collection of the pictures in a
  folder, shown as thumbnails, and a viewer with fit-to-window, zoom (wheel or +/-) and pan,
  next/previous (arrow keys), rotate (Ctrl+R), a slideshow (F5) and animated GIFs. **Edit**
  opens the picture in Apex Paint, and Delete sends it to the Garbage Bin. Right-click a
  picture for **Set as desktop background**. **Sample Pictures** come with ApexOS.
- **Desktop Background** (Control Panel) takes PNG, JPG and GIF pictures as well as BMP.
- **Apex Paint** reads and writes PNG, JPG and GIF as well as BMP.
- **Media Player** plays MP3s (with their title and artist from the ID3 tags).
- **Floppy disks**: drives A: and B: (1.44 MB and 720 KB disks, FAT12). Computer shows
  "No disk" for an empty drive, and notices when you swap the disk.
- **Zip drives** (and other ATAPI removable disks such as LS-120) on the IDE controller show up
  as Removable Disk drives after the CD drives.
- **USB drives**: plug a USB stick in and it gets the next free drive letter; Computer shows it
  straight away. Pull it out and the letter goes away. FAT12, FAT16, FAT32, exFAT and NTFS sticks
  work (Milestone 23); a partitioned stick shows its first partition.

### Apps and games (Milestone 10)

- **Garbage Bin**: ApexOS's Recycle Bin, on the desktop. Deleting something moves it into the
  bin, and the icon fills up. Open the bin to **Restore** items to where they came from, delete
  single items, or **Empty the Garbage Bin**. **Shift+Delete** deletes permanently. Each account
  has its own bin, and since Milestone 11 every writable drive has one (`X:\Garbage`, like
  Windows' `$Recycle.Bin`), so deletes on floppies and USB drives can be undone too. The window
  shows the bins of all the drives together.
- **Apex Paint** (Accessories): pencil, brush, airbrush, eraser, fill, colour picker, line,
  rectangle, ellipse and rounded rectangle, with four sizes and outline/fill modes. Left-click
  the palette for the drawing colour and right-click it for the background colour. It has
  undo/redo (Ctrl+Z / Ctrl+Y), flips, invert colours, canvas sizes and a drag handle on the
  canvas corner. It opens BMP, PNG, JPG and GIF pictures and saves in any of those (pick the
  type with the file name's extension; F12 is Save As).
- **Solitaire** (Games): Klondike with Draw One or Draw Three and Windows scoring. Drag cards,
  double-click to send a card home, right-click to send everything that fits, and use F2 for a
  new deal. Win to see the bouncing cards (Alt+Shift+2 wins instantly, just like in Windows 7).
- **Media Player**: a playlist, seek bar, shuffle, repeat, its own volume, and Bars / Wave /
  Ambience visualizations. It comes with original **Sample Music** tracks and plays PCM WAV and
  MP3 files ("Add files...", or double-click one). Keys: Space play/pause,
  Ctrl+F / Ctrl+B next/previous.
- **Apex Pinball** (Games): the Nebula table. Milestone 11 replaced it with 3D Pinball (below).

### Users and real programs (Milestone 9)

- **Start menu**: laid out like Windows 7. Your most used programs are on the left, with
  **All Programs** (Accessories, Games, System Tools) and a search box under them: just start
  typing, then press Enter. Your picture, your Documents and Pictures folders, Computer, Control
  Panel, Task Manager and **Run...** are on the right. The arrow next to **Shut down** has
  Switch user, Log off, Lock and Restart. It's drawn in every theme family.
- **User accounts**: the name you give Setup becomes the first administrator, and it signs in
  by itself until it has a password. Add people in **Control Panel > User Accounts**: names,
  passwords, the eight account pictures, and Administrator or Standard user. Each person has
  their own desktop, folders and settings in `C:\Users\<name>`.
- **Welcome screen**: shows a tile for each account and a password box. **Win+L** locks the
  computer. **Switch user** and **Log off** are on the Start menu's arrow. ApexOS runs one
  person at a time, so switching to someone else signs the first person out (programs with
  unsaved work ask first).
- **Run as administrator / UAC**: administrators run programs as standard users. Right-click a
  program on the Start menu and choose **Run as administrator**, or press **Ctrl+Shift+Enter**
  in the search box. The screen dims and asks first: an administrator clicks Yes, and a standard
  user types an administrator's password. The window's title then starts with
  "Administrator:". Changing `C:\ApexOS` or other people's folders needs this. Computer and the
  desktop ask for permission, while Notepad and the Command Prompt say "Access is denied" unless
  they're elevated. Shield links in User Accounts ask too.
- **Task Manager** (Ctrl+Shift+Esc, or right-click the taskbar): Applications (End Task,
  Switch To, New Task), Processes, Performance graphs and Users.
- Shortcuts: **Win+E** opens Computer, **Win+R** opens Run, and **Win+D** shows the desktop.

### Theme families (Milestone 8)

Personalize now has a tab for each family. A family changes how everything is drawn: window
frames and caption buttons, the taskbar and start button, the start menu, right-click menus and
push buttons.

| Family | Themes | Look |
|---|---|---|
| Fluent | Fluent Dark (the default), Fluent Light | Solid "mica" frames, flat caption buttons, a centred taskbar of icons, a centred start menu |
| Aero | Aurora, Meadow, Lagoon, Sunset, Midnight | Glass frames over a blurred wallpaper |
| Metro | Metro Light, Metro Dark | Flat square frames in one colour, centred titles |
| Kid's Toy | Blue, Olive Green, Silver | Rounded glossy title bars, a green start button, a bright taskbar |
| Classic | Classic | Grey 3D bevels, navy title bars, a teal desktop |

Window Color, Desktop Background, intensity and transparency work with every family. Apps keep
their light interiors in the dark themes, like classic programs on Windows 11.

### Control Panel (Milestone 7)

Open **Control Panel** from the start menu (or type `control` in the Command Prompt).

- **Display**: pick a screen resolution from 800 × 600 up to 1920 × 1200. The screen switches
  straight away and asks "Do you want to keep these display settings?"; if you don't answer in
  15 seconds it goes back, like Windows. The choice is used every time ApexOS starts (the boot
  screens stay at 1024 × 768). Also on the desktop right-click menu as **Screen resolution**.
  This needs VirtualBox's VBoxVGA, VBoxSVGA or VMSVGA adapter (QEMU and Bochs work too).
- **Desktop Background**: the five wallpapers, twelve solid colours, or your own BMP picture
  from any drive, shown as Fill, Fit, Stretch, Tile or Center.
- **Window Color**: sixteen colours or your own from the colour mixer (hue, saturation,
  brightness) for the glass, taskbar and start menu, plus intensity and transparency.
  Both apply as you click; Cancel puts things back. Picking a theme resets them.
- **Screen Saver**: Bubbles, Aurora, Starfield, Mystify, ApexOS Logo or Blank, with a live
  preview, a Preview button and the wait time. Any key or mouse movement wakes it.
- **Taskbar and Start Menu**: auto-hide, small buttons, taskbar at the top or bottom, and
  whether to show the clock, the volume icon and the Show desktop button. Right-click the
  taskbar for Show the desktop and Properties; right-click a taskbar button to minimise,
  restore or close that window.
- **Personalization** now has Desktop Background, Window Color, Sounds and Screen Saver links
  along the bottom, like Windows 7. Sound and System are in Control Panel too.

### Feels like Windows (Milestone 6)

- **Desktop right-click menu**: View (Large, Medium and Small icons, Show desktop icons),
  Sort by (Name, Size, Item type, Date modified), Refresh, Paste, New > Folder / Text Document,
  and Personalize. Submenus open on hover or with the arrow keys.
- **Desktop files**: the desktop shows your Desktop folder (`C:\Users\<name>\Desktop`). Setup
  puts a "Welcome to ApexOS" note there. Double-click to open, right-click for Cut, Copy, Delete
  and Rename. With the desktop selected: arrows, Enter, Delete, F2, F5, Ctrl+C/X/V,
  Ctrl+Shift+N for a new folder, and Alt+F4 for the Shut Down ApexOS dialog.
- **Copying and moving**: Cut, Copy and Paste in Computer (right-click or Ctrl+X/C/V) and on the
  desktop. Anything longer than a moment shows a progress window: percent complete in the title
  and taskbar, time remaining, More details (current file, items remaining, speed) and Cancel.
  A name clash asks Copy and Replace / Don't copy / Copy, but keep both files, with "Do this for
  all conflicts". Pasting into the same folder makes "Name - Copy". Moves on the same drive are
  instant; deleting a folder shows progress too.
- **Drive Properties**: right-click a drive in Computer (or press Alt+Enter) for used and free
  space in bytes, capacity, the file system and a 3D pie chart.
- **Error dialogs**: failures show a proper dialog with a red X, a yellow triangle, a blue "i"
  or a question mark, and a plain-English reason ("There is not enough space on the disk.").
  Opening a file ApexOS has no program for offers "Open with Notepad".
- **System sounds**: every kind of message has its own sound (Critical Stop, Exclamation,
  Asterisk, Question), plus Start and Exit ApexOS, Default Beep, Notification, Delete Files,
  Start Navigation, Minimize, Maximize, Restore, Menu Popup, and Open and Close Program.
- **Sound schemes**: right-click the speaker by the clock and choose **Sounds** (or use the
  Sounds button in Personalize). Pick ApexOS Default (glass chimes), Calm (marimba) or Retro
  (chip tunes), or No Sounds; change single events, Test them, and use OK / Cancel / Apply.
- **Volume**: click the speaker for a volume slider and mute button.

### Things to try

- In **Computer**, double-click a drive or folder to open it. Back, Up, and Backspace go back up.
  Selecting a `.txt` file shows a preview of its contents.
- Drag a window by its title bar, minimise it, and bring it back from the taskbar.
- Click the **start orb** or press the **Windows key** for the start menu. **Restart** and
  **Shut down** work: shutdown powers the VM off through ACPI.
- In VirtualBox, install the Guest Additions from their disc, drag a file from your computer onto
  the VM window, then run a **Quick Scan** in **Apex Security** and look at the **Event Viewer**.
- Hold **Right Ctrl** and press **Scroll Lock twice** to trigger a deliberate stop screen. This
  is the same crash hotkey NT has.

## Building

You need Linux with `gcc` (32-bit capable), `nasm`, GNU `ld`/`objcopy` (with PE support, as in
standard binutils), and Python 3 with Pillow and NumPy.

```
make            # -> build/ApexOS-M17.iso, ApexOffice.iso, ApexGames.iso and ApexGuestAdditions.iso
make ga         # just the Guest Additions disc
make clean
```

No mkisofs or GRUB is required. The ISO builder (`tools/mkiso.py`) and the boot loader are
part of the project.

### Build outputs

| File | What it is |
|---|---|
| `build/APXLDR.BIN` | Boot manager: an El Torito no-emulation boot image, the counterpart of NTLDR. Setup also copies it to the hard disk |
| `build/APXMBR.BIN` | Master boot record code that Setup writes to the hard disk |
| `build/APEXKRNL.EXE` | The kernel, as a PE32 "native subsystem" executable like `ntoskrnl.exe`, loaded at `0x80100000` |
| `build/iso/APEX/...` | Fonts, cursors, icons, start orb, the five theme wallpapers and thumbnails, and sounds (the `\SystemRoot` tree) |
| `build/ApexOS-M17.iso` | The bootable install/live CD |
| `build/ApexOS-Server-M17.iso` | The ApexOS Server disc: the same system with `\\APEX\\SERVER.INI` on it (`make server`) |
| `build/sdk/APEXOS.DLL` | The import library programs link against (the kernel's exports) |
| `build/office/disc/` | The Apex Office disc: `SETUP.EXE`, `OFFICE\\WRITE.EXE`, `SHEETS.EXE`, `SHOW.EXE`, icons and samples |
| `build/ApexOffice.iso` | The Apex Office disc image (a data disc, not bootable) |
| `build/ga/disc/` | The Apex Guest Additions disc: `SETUP.EXE`, `GA\\GUESTADD.EXE` (the service program) and its icons |
| `build/ApexGuestAdditions.iso` | The Apex Guest Additions disc image |

## How it is built (the NT parallels)

```
boot/mbr/mbr.asm  hard disk master boot record: loads APXLDR from the sectors before C:
boot/apxldr/      APXLDR boot manager
  stub.asm          16-bit: "press any key to boot from CD", F8 menu, A20, E820 memory map,
                    disc and disk reads (INT 13h), VESA mode, enter pmode
  osloader.c        32-bit: maps the PE kernel, enables paging, builds LOADER_PARAMETER_BLOCK
boot/inc/arc.h    loader <-> kernel interface (LOADER_PARAMETER_BLOCK)

kernel/           "ntoskrnl"
  io/file.c       File objects, volume mounting (VPB), path parsing through device objects,
                  handles, and ZwCreateFile/ZwReadFile/ZwWriteFile/ZwQueryDirectoryFile...
  io/cache.c      Block cache (write-through)
  ke/             Kernel: GDT/IDT/TSS/PCR, IRQLs, interrupts, DPCs, threads, preemptive
                  32-level priority scheduler, events/semaphores/timers, waits, KeBugCheckEx
  hal/            HAL: 8259 PIC (IRQs at vector 0x30 like NT), 8254 timer, RTC, PCI config,
                  ACPI soft-off, reboot, boot video (Inbv) for the stop screen
  mm/             Memory manager: physical page bitmap, 2 GB/2 GB split with KSEG0 at
                  0x80000000, MmMapIoSpace, contiguous DMA memory
  ex/             Executive: pool allocator (ExAllocatePoolWithTag), fast mutexes
  ob/             Object manager: typed, reference-counted objects in a namespace
                  (\Device, \Driver, \ObjectTypes, \GLOBAL??, symbolic links)
  io/             I/O manager: DRIVER_OBJECT / DEVICE_OBJECT, IRPs, IoCallDriver, boot drivers
  rtl/ kd/        Run-time library (strings, UNICODE_STRING, printf), DbgPrint to COM1

drivers/
  video/apxvid.c      \Device\Video0 (VESA linear framebuffer)
  video/vmsvga.c      VMware SVGA II (VirtualBox VMSVGA / VBoxSVGA): modes, FIFO, pointer
  video/svga3d.c      the 3D desktop on SVGA3D (experimental)
  video/virtiogpu.c   QEMU's virtio-gpu: virtqueues, 2D resources, pointer, window-size events
  video/virgl.c       the 3D desktop on VirGL (experimental)
  bus/pci.c           PCI enumeration, \Device\NTPNP_PCIxxxx device objects
  input/inpclass.c    kbdclass / mouclass (\Device\KeyboardClass0, \Device\PointerClass0)
  input/i8042prt.c    PS/2 keyboard and wheel mouse
  input/vboxguest.c   mouse integration with the VirtualBox host (absolute pointer)
  sound/apxaud.c      \Device\Wave0: 8-voice software mixer with resampling
  sound/ac97.c        Intel ICH AC'97 miniport
  sound/sb16.c        Sound Blaster 16 miniport (16-bit auto-init DMA)
  storage/atapi.c     IDE hard disks, CD drives and Zip drives (PIO), MBR partitions, drive
                      letters: \Device\Harddisk0\Partition0, \Device\HarddiskVolume1,
                      \Device\CdRom0, \Device\Removable0
  storage/floppy.c    floppy disk controller (DMA), \Device\Floppy0, like flpydisk.sys
  usb/ehci.c ohci.c   USB 2.0 and USB 1.1 host controllers (polled)
  usb/usbstor.c       USB devices on the root ports and USB mass storage (Bulk-Only
                      Transport, SCSI commands): \Device\UsbDisk0, like usbstor.sys

fs/
  cdfs/cdfs.c         ISO 9660 + Joliet (read-only), like cdfs.sys
  fat/fat.c           FAT12, FAT16 and FAT32 read/write with long file names, like fastfat.sys
  fat/fatfmt.c        FAT32 formatter

apexwin/          "win32k": GDI surfaces, alpha blending, anti-aliased text, glass
                  material, boot splash
  shell.c         desktop shell and window manager: overlapping, resizable windows,
                  maximize and Aero Snap, popup menus, taskbar, start menu, the theme
                  engine and settings, input
  personalize.c   the Personalize window (themes, glass intensity, transparency)
  notepad.c       Notepad
  cmd.c           Command Prompt (console window and command interpreter)
  mine.c          Minesweeper
  comdlg.c        common dialogs: message box, Open/Save As, input box, text box control
  explorer.c      the Computer window (file browser)
  syscheck.c      the System Information window (hardware and feature status)
  setup.c         Setup: installs ApexOS on the hard disk
  paint.c photos.c mplayer.c garbage.c solitaire.c pinball.c   the apps and games
  spacecadet/     3D Pinball - Space Cadet: the decompiled game (C++), and in port/ its C++
                  runtime, C library, SDL stand-ins and MIDI synthesizer; pinball.c is its window
  codec.c, fp_*.c the picture and MP3 codecs (bundled stb_image, stb_image_write and minimp3;
                  they use the FPU, so they only run on the desktop thread)
tools/            mkiso.py (ISO 9660 + El Torito), mkassets.py (fonts, wallpaper,
                  orb, cursor, sounds), mkbootfont.py
```

The code uses NT names and conventions throughout (`NTSTATUS`, `KeWaitForSingleObject`,
`IoCreateDevice`, `IRP_MJ_READ`, `ObReferenceObjectByName` and so on). It is an independent
implementation, not Windows source code.

## How an installed system starts

```
sector 0            ApexOS MBR code + partition table
sectors 1-63        APXLDR (its boot table points at the sectors below, 512 bytes each)
sectors 64-...      boot modules: kernel, fonts, cursor, orb (compressed; APXLDR unpacks them)
sector 8192-...     C: (FAT32)  ->  C:\ApexOS is \SystemRoot (wallpapers, sounds, icons, settings)
                    (C: starts at sector 2048 on disks set up before Milestone 11)
```

The BIOS loads the MBR, the MBR loads APXLDR, and APXLDR loads the boot modules and starts the
kernel with `/BOOTMEDIA=HDD`. The kernel looks for `\ApexOS` on the active partition of disk 0
first (Setup marks the one it installed to), then on the others, and points `\SystemRoot` at it.
That partition becomes **C:**, whichever partition it is; the CD drives come next (D:), then the
other partitions. Disks can have up to four primary partitions; Setup's disk page makes, deletes
and formats them while the system runs (`IoCreatePartition`, `IoDeletePartition`,
`IoFormatPartition` in `drivers/storage/atapi.c`).

## Testing

- There is a hidden developer boot option: press **9** in the Advanced Boot Options (F8) menu.
  It runs a file system self-test that sets up the disk if it is blank, then creates nested
  folders, long and short names, a 70 KB file, 60 files in one folder, renames, moves between
  folders and deletes.
  Results go to the debug log on COM1.
- During development the FAT32 volumes ApexOS wrote were checked with Linux's `fsck.fat`.
  ApexOS was also tested on a disk formatted by Linux `mkfs.fat`.
- `make test` (tools/runtests.py) boots both Full discs in QEMU, with BIOS on one and two
  processors and with UEFI firmware (64-bit and 32-bit) when `OVMF64`/`OVMF32` point to OVMF
  images, and runs SELFTEST in each.
- The exFAT and NTFS drivers were tested on the build machine against `fsck.exfat` and
  ntfs-3g's tools, with thousands of files, renames, deletes and full disks, at cluster sizes from
  512 bytes to 64 KB.
- Networking and Apex Browser were tested against a local web server (HTTP and HTTPS) through
  an emulated NE2000. `make B=build-test EXTRA_CA=ca.pem` builds an ISO that also trusts a test
  certificate authority, so a local HTTPS server can be used.

## Known limits

- Setup installs on the first IDE hard disk, as one FAT32 drive C:. It can't resize or remove
  other partitions, so use a new, empty disk (or one ApexOS set up before).
- Disks on IDE, SATA (AHCI) or NVMe. Setup installs on FAT32; exFAT and NTFS drives can be read
  and written but not installed on, and ext4 drives are read-only. NTFS is written only when the
  volume is clean (Windows shut down fully, no hibernation file).
- Only one disk partition is set up.
- The 3D-accelerated desktop needs VirtualBox's older SVGA3D command set. VirtualBox 7 on a
  Windows host draws 3D only through its DirectX 11 back end, which skips those commands, so
  there the desktop stays 2D (Display says why); everything works the same without it.
- Notepad++ (x64) runs, but its toolbar and status bar are left unpainted (black).
- 64-bit ApexOS runs 32-bit POSIX programs (the games) but has no 64-bit POSIX programs; a
  live session started from the disc has no drive C:, so Windows programs that keep settings
  in AppData need an installed ApexOS.
- Media Player plays WAV and MP3, not WMA, AAC or OGG.
- 3D Pinball's game files are the user's own copy of the Windows XP files, included on the disc. Its music is played by a simple
  built-in synthesizer, so it sounds plainer than on Windows, and it shares the one music
  channel with Media Player. The window can be resized but there's no full screen yet.
- USB: drives only (no USB mouse, keyboard or tablet yet), plugged straight into the computer
  (no USB hubs), on a USB 1.1 or 2.0 controller (not USB 3.0/xHCI). The USB and Zip drivers were
  written to the specifications but couldn't be tried in the test emulator, which has neither;
  if one gives trouble, the F8 options turn USB off.
- Floppy and Zip disks are noticed when they're swapped, but a disk swapped while a file on it
  is open isn't handled gracefully.
- Drive labels can't be changed yet.
- Uses the first 512 MB of RAM. Single CPU only.
- No Intel HD Audio yet.
- Networking is IPv4 over Ethernet, with DHCP (no static addresses yet), and no IPv6.
- Apex Browser's JavaScript (Duktape) has no `XMLHttpRequest`/`fetch`, canvas or ES2015+ syntax
  (arrow functions, `let`/`const`, classes, `async`), so sites built entirely by script bundles
  (YouTube, most web apps) still show only what their HTML says. It speaks HTTP/1.1 with TLS 1.2
  (sites that only offer TLS 1.3 can't be opened) and asks for pages uncompressed. No video,
  audio, SVG pictures, web fonts, `grid-template-areas`, `z-index` (later boxes paint on top),
  bookmarks, tabs or downloads yet.
- Window positions and sizes are not remembered across restarts (the theme is).
- Changing the resolution while running needs a Bochs-style VBE adapter (all of VirtualBox's
  adapters have it); otherwise Display shows the current resolution only. 32-bit colour only.
- Settings live in a small text file until ApexOS gets a registry.
- Accounts and UAC follow Windows' rules, but there is no real security boundary yet:
  everything runs in kernel mode, and passwords are only lightly hashed.
- Every app runs as one window in the desktop thread: there are no user-mode processes yet, so
  Notepad and the Command Prompt are single-instance. Installed programs run the same way, in
  kernel mode, one window each (opening another document asks to save the current one).
- Apex Office reads and writes its own formats, RTF, CSV and text; not .docx, .xlsx or .pptx.
  Apex Write has no tables or pictures in documents and no printing; Apex Sheets has one sheet
  per workbook.

- Windows programs: 32-bit only (no 16-bit or 64-bit programs), no DirectX (DirectDraw, Direct3D,
  DirectSound) or Internet Explorer controls, no printing, and UDP and listening sockets aren't
  supported. They run in kernel mode like everything else in ApexOS, so their address spaces
  keep programs apart but don't protect the system.
- Apex Security knows a short list of signatures and a few heuristics: it shows how an
  antivirus works rather than replacing a real one. It doesn't scan inside archives.

## Credits

ApexOS is written from scratch, except for these libraries it bundles. In `apexwin/ext/`,
unchanged:

- [stb_image and stb_image_write](https://github.com/nothings/stb) by Sean Barrett (public
  domain / MIT): reading PNG, JPEG, GIF and BMP, and writing PNG and JPEG
- [minimp3](https://github.com/lieff/minimp3) by lieff (CC0): MP3 decoding

For JavaScript (Milestone 17):

- [Duktape](https://duktape.org/) 2.7.0 by Sami Vaarala and contributors (MIT licence), in
  `apexwin/js/` (`DUKTAPE-LICENSE.txt`); `duk_config.h` is set up for ApexOS (its clock, time
  zone and the 4-second script time limit)

For networking:

- [BearSSL](https://bearssl.org/) 0.6 by Thomas Pornin (MIT licence), in `ext/bearssl/`: TLS
- Mozilla's list of trusted certificate authorities, as packaged by
  [certifi](https://github.com/certifi/python-certifi) (Mozilla Public License 2.0), in
  `tools/assets/cacert.pem`; Apex Browser trusts the same authorities as Firefox
- The browser's fonts are [Inter](https://rsms.me/inter/) (SIL Open Font License) and
  [DejaVu](https://dejavu-fonts.github.io/) Serif and Sans Mono (free licence), turned into
  ApexOS bitmap fonts at build time

For ported programs (Milestone 14):

- [musl](https://musl.libc.org/) 1.2.5 (MIT licence), in `ext/musl/`: the C library POSIX programs
  are built against
- LLVM's [compiler-rt](https://compiler-rt.llvm.org/) builtins (Apache 2.0 with LLVM exceptions),
  in `ext/compiler-rt/`
- [ClassiCube](https://github.com/ClassiCube/ClassiCube) by UnknownShadow200 and contributors
  (BSD 3-clause), in `ext/classicube/`, with its texture pack and sounds (see
  `ext/classicube/sound-credits.md`); ApexOS's window and sound backends are in
  `games/classicube/`. It brings [DejaVu Sans](https://dejavu-fonts.github.io/) on the games disc.
- [Bochs](https://github.com/bochs-emu/Bochs) by Kevin Lawton and the Bochs project (GNU LGPL
  2.1 or later), in `ext/bochs/` (the commit is in `APEXOS-SOURCE.txt`), with the Bochs BIOS and the
  LGPL VGA BIOS: Apex Internal PC's virtual PCs. The ApexOS display, keyboard and mouse are in
  `ports/bochs/apexgui.cc`, under the same licence; the licence goes with it as
  `C:\ApexOS\IPC\COPYING.TXT`.
- [RetroArch](https://github.com/libretro/RetroArch) 1.22.2 by the libretro team (GPL v3), in
  `ext/retroarch/` (the files the ApexOS build uses; changes listed in `ext/retroarch/APEXOS.md`);
  the ApexOS frontend, video, input and sound drivers are in `games/retroarch/`
- The libretro cores in `ext/cores/` (see its README): [FCEUmm](https://github.com/libretro/libretro-fceumm)
  (GPL v2), [Snes9x 2005](https://github.com/libretro/snes9x2005) (Snes9x licence, non-commercial),
  [Genesis Plus GX](https://github.com/libretro/Genesis-Plus-GX) (non-commercial),
  [mGBA](https://github.com/libretro/mgba) (MPL 2.0) and
  [PCSX ReARMed](https://github.com/libretro/pcsx_rearmed) (GPL v2), with their `.info` files from
  [libretro-core-info](https://github.com/libretro/libretro-core-info)
- [UZDoom](https://github.com/UZDoom/UZDoom) by the UZDoom team and the GZDoom/ZDoom authors
  (GPL v3, its logo CC BY-SA 4.0), in `ext/uzdoom/` (changes listed in `ext/uzdoom/APEXOS.md`),
  with the libraries it brings (ZMusic, ZWidget, FluidSynth, FreeType, HarfBuzz and others; see
  their folders under `ext/uzdoom/libraries` and `ext/uzdoom/src/common/thirdparty`); the ApexOS
  platform layer is in `games/uzdoom/port/`
- LLVM's [libc++, libc++abi and libunwind](https://libcxx.llvm.org/) 18.1.8 (Apache 2.0 with LLVM
  exceptions), in `ext/llvm-runtimes/`: the C++ library for ported programs

and 3D Pinball, whose source is the decompilation in `apexwin/spacecadet/`:

- [SpaceCadetPinball](https://github.com/k4zmu2a/SpaceCadetPinball) by Andrey Muzychenko and
  contributors (MIT licence, see `apexwin/spacecadet/LICENSE.txt`), a decompilation of
  3D Pinball for Windows - Space Cadet (Cinematronics / Maxis, published by Microsoft). ApexOS
  changes: the SDL, SDL_mixer and Dear ImGui parts are replaced (`port/`), only the English
  texts are kept, and the menus and dialogs are ApexOS ones. The game data is not included.

The sample pictures and the sample music were made for ApexOS.

## Roadmap

1. ✅ Boot, kernel core, graphics, keyboard and mouse, sound
2. ✅ Disk driver (ATA/ATAPI) and the multi-level file system
3. ✅ Window manager and the five Frutiger Aero themes
4. ✅ Command terminal, Notepad, Minesweeper
5. ✅ Install and first boot: Setup, animated boot screen, F8 options, test features removed
6. ✅ Feels like Windows: error dialogs, system sounds and sound schemes, a copy progress dialog,
   drive properties, a fuller desktop right-click menu
7. ✅ Control Panel: display resolution, taskbar settings, custom colours and wallpapers,
   screensavers
8. ✅ Theme families: Fluent (the new default), Metro, Luna and Windows 9x styles
9. ✅ Users and real programs: user accounts, Run as administrator, a Windows 7-style start menu,
   Task Manager
10. ✅ Apps and games: Apex Paint, Solitaire, Media Player, Pinball, and the Garbage Bin
    (Milestone 11 swapped Apex Pinball for the real 3D Pinball - Space Cadet)
11. ✅ Hardware: floppy and Zip disks, USB drives, plus pictures (PNG, JPG, GIF, Photos) and MP3s
12. ✅ Network and browser: Ethernet, TCP/IP, TLS, and Apex Browser
13. ✅ Apex Office: separate programs (a loader, an SDK, Programs and Features), and Apex Write,
    Sheets and Show on their own disc
14. ✅ 3D and games: OpenGL (Apex GL, drawn by the CPU), ClassiCube, RetroArch and UZDoom on the
    Apex Games disc (VirtualBox's 3D acceleration and Vulkan aren't used)
15. ✅ The installer environment: Setup on the disc like Windows PE, product keys and editions,
    upgrade or custom install, a disk utility, features, account, picture, theme and background
16. ✅ Smooth games and graphics: a PM-timer clock, a write-combined frame buffer, sound thread
    priority and deeper sound buffers, a frame-rate counter; VMSVGA/VBoxSVGA with auto-resize and a
    hardware pointer, Windows 7 window animations, an experimental 3D-accelerated desktop
17. ✅ Windows compatibility and the rest: Windows programs (Win32), the VirtualBox Guest
    Additions on their own disc (clipboard, shared folders, drag and drop), Administrative Tools (Disk Management,
    Event Viewer, Network Utilities, System), Apex Security, and JavaScript in Apex Browser
