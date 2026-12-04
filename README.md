# BlesKernOS 0.10

**An alpha operating system for 32-bit x86 PCs, written in C and assembly.**

BlesKernOS is an experimental operating system featuring its own bootloader, kernel, graphical desktop, native applications, device drivers, and compatibility layers.

Inspired by the desktop operating systems of the 1990s, the project aims to combine a classic computing experience with more advanced operating-system features.

**Status:** Alpha — actively developed. Not intended for production use.

## Screenshots

<img width="1366" alt="BlesKernOS 0.9 Alpha screenshot 1" src="https://github.com/user-attachments/assets/3a786152-6267-45a7-81fd-afa594d82fcb" />

<img width="1366" alt="BlesKernOS 0.9 Alpha screenshot 2" src="https://github.com/user-attachments/assets/b11d4967-e81b-408b-af15-44dc803e4189" />

<img width="800" height="601" alt="BlesKernOS desktop screenshot" src="https://github.com/user-attachments/assets/2df3826f-165a-4356-bb1e-f134f7384d7e" />

<img width="1366" alt="BlesKernOS 0.9 Alpha screenshot 4" src="https://github.com/user-attachments/assets/0966cb7a-3698-4d9f-8c7a-e385f7ca6980" />

## What's new in 0.10?

- **Installer and first boot.** The refreshed setup uses native system fonts,
  installs from CD packages, and lets you set the computer name, LAN workgroup,
  and folder-sharing permissions.
- **Local networking.** Network Neighborhood and the LAN services discover
  peers and provide access to configured shares. [LAN guide](docs/LAN.md)
- **Graphics.** Vision tracks changed regions and can use GPU composition on
  supported adapters. VirtIO/VirGL and Mesa have expanded 3D paths, and Rage 128
  and Intel 852/855 have legacy acceleration paths with software fallbacks.
  The Intel driver can switch to compatible BIOS VBE modes from Display
  Properties on single-CPU systems. [TravelMate 250](docs/platform/travelmate250.md)
- **Applications and libraries.** Native `.LBS` shared libraries cover common
  media and graphics services. The desktop includes the experimental Jelly
  Aquarium screensaver where its rendering backend is available.
- **Storage and hardware.** BFS4 journal, cache, and read-ahead improvements
  accompany IDE and USB work for older PCs, including the Acer TravelMate 250
  and Dell Latitude C600.
- **Wine 11.** TinyX integration, graphics compatibility, and startup and
  memory work support selected Win32 applications. Compatibility and
  performance vary by application. [Wine port](ports/wine/README.md)

## Features

| Component | Capabilities |
|---|---|
| Architecture | 32-bit x86 |
| Kernel | Protected mode, SMP, preemptive scheduling, Ring 3, paging |
| Desktop | Window manager, taskbar, graphical applications |
| Storage | BFS4, ATA/IDE, AHCI, FAT12/16/32, ISO9660, USB storage |
| Graphics | VGA/VESA, VMware SVGA-II, VirtIO GPU, ATI Rage 128, Intel 852/855 |
| 3D | TinyGL, Mesa 3.5, experimental GPU acceleration |
| Networking | Ethernet, IPv4, HTTP, HTTPS/TLS 1.2 |
| Audio | Sound Blaster 16, AC'97, PC speaker, MIDI |
| Compatibility | Experimental Wine 11 port |
| Drivers | Loadable `.DVR` modules |
| Development | Native SDK, ELF32 applications, system utilities |

### Included software

BlesKernOS includes a File Browser, Text Editor, Calculator, Calendar, Paint, Image Viewer, Control Panel, Process Manager, MIDI player, system utilities, and various graphical demos.

Ports and compatibility projects include NetSurf, Doom-related support, and Wine.

### Windows applications

BlesKernOS includes an experimental port of **Wine 11**, running on an i386 Linux-compatible ABI implemented within the operating system.

This allows selected Windows applications to run without Windows itself.

Compatibility, performance, and application startup times are still being improved.

More information: [Wine port documentation](ports/wine/README.md).

## Building and running

### Requirements

- Linux or WSL2, with the checkout in a path without spaces
- GNU Make, GCC/G++ with i386 multilib, NASM, Binutils, and Python 3.12 or later
- i686 MinGW-w64 GCC and 32-bit X11 runtime libraries for Wine integration
- Autoconf, Automake, Libtool, X.Org macros and protocol headers for TinyX
- Ninja, Bison, Flex, pkg-config and Python venv for Gallium
- `mtools` and `xorriso` for the installer ISO, and QEMU for running it

On Debian or Ubuntu, install `xutils-dev` and `libxtst-dev` for the X.Org
macros and XTest headers. Enable the
`i386` architecture if needed and install the 32-bit X11, Xau, Xdmcp, and
FreeType libraries. See the [graphics port guide](ports/wine/graphics/README.md)
for the Wine graphics build.

Build the User edition:

```bash
make -j"$(nproc)" user
```

Run it in QEMU:

```bash
make EDITION=user run
```

On Windows, use the native QEMU/WHPX launcher from the repository root:

```powershell
.\tools\run_windows.cmd
```

It runs two CPUs with hardware acceleration and a compatible emulated interrupt
controller. Disk writes are temporary by default; add `-Persistent` to retain
them. See [Windows/WHPX setup and validation](docs/platform/windows-whpx.md)
for image selection, SMP options and the diagnosed interrupt-injection failure.

Build the Developer edition:

```bash
make developer
```

### Installer

Build and launch the installer ISO:

```bash
make iso-user
make EDITION=user run-iso
```

For additional build targets and development information, see the [repository guide](docs/README.md).

The default build fetches the versioned Wine runtime and checks its SHA-256.
To use a locally built runtime, pass `WINE_PACKAGE=/path/to/package`.
Build outputs go under `build/`. The repository contains the source, runtime
assets, and build inputs. Installer media, local Wine packages, VM disks,
and captured test output stay outside the published tree.

## Project structure

```text
boot/       Bootloader
kernel/     Kernel and low-level subsystems
gui/        Graphics and windowing
system/     Desktop, drivers, services and utilities
programs/   Native applications
ports/      Ported third-party software
libs/       System libraries
sdk/        Native development SDK
docs/       Technical documentation
tests/      Tests and validation
```

## Current status

BlesKernOS is an **Alpha-stage research and hobby project**.

Although many features are functional, hardware compatibility varies, and several components remain experimental.

Current development priorities include kernel stability, memory protection, driver reliability, graphics performance, Wine compatibility, and broader testing on real hardware.

## Development approach

BlesKernOS is developed through an AI-assisted workflow involving architectural planning, code generation, debugging, integration, and testing.

The project combines original operating-system components with ports of existing open-source software. It is not a claim that every included line of code was written from scratch.

## License and credits

Original BlesKernOS code is distributed under the MIT License unless otherwise indicated.

Third-party software and assets retain their respective licenses. Some bundled components have unresolved provenance or redistribution restrictions and require further review.

See [NOTICE.md](NOTICE.md), [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md), and [LICENSES](LICENSES/README.md) for details.

The project incorporates or draws upon work from Wine, TinyGL, Mesa, BearSSL, DoomGeneric, NetSurf, and other open-source projects and technical references.

---

**BlesKernOS 0.10 Alpha — an experimental operating system, still evolving.**
