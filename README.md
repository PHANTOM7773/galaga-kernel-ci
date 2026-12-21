# Galaga (CMF Phone 2 Pro) Kernel CI — ColorOS 17

GitHub Actions workflow to build a **KMI-safe `6.1.138` GKI kernel** from `nothing-galaga/kernel_manifest-6.1` with **KernelSU-Next** and **TCP BBR**, preserving 100% compatibility with stock Nothing OS B4.0 `vendor_dlkm` / `vendor_boot` modules.

## Quick Setup
1. Create a new GitHub repository (or push this folder to one of yours):
   ```bash
   cd /Users/yps/dev/port/port-okay/galaga-kernel-ci
   git init
   git add .
   git commit -m "Add Galaga GKI 6.1 + KernelSU-Next workflow"
   git branch -M main
   # Replace <USER>/<REPO> with your GitHub repo:
   git remote add origin https://github.com/<USER>/<REPO>.git
   git push -u origin main
   ```
2. On GitHub → **Actions** tab → **Build Galaga 6.1 Kernel (GKI + KernelSU-Next)** → **Run workflow**.
3. Download `galaga-6.1-kernel-artifacts`:
   - `boot-galaga.img` (prebuilt AVB hash-footer `boot.img`)
   - Or run `./repack_boot_local.sh /path/to/Image.lz4` locally to repack `stock_NOS_cmf_phone_2_pro/boot.img` signed with `testkey_rsa2048.pem` -> `port-for-galaga/boot-galaga-ksun.img`.
4. Flash in bootloader mode (`adb reboot bootloader`):
   ```bash
   fastboot flash boot /Users/yps/dev/port/port-okay/port-for-galaga/boot-galaga-ksun.img
   fastboot reboot
   ```
5. Install **KernelSU Next Manager** APK, zip `ksu_galaga_tuning/` cleanly, and install it as a KernelSU module for `uclamp` + BBR + 4 GB zram boot tuning.
