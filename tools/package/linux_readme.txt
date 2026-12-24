METAL GEAR ACID - made on this computer from your own disc

DO NOT SHARE THIS FOLDER
  It holds program code made from the game, and maybe a copy of your disc.
  It is only for you, the owner of the disc. Do not upload it or pass it on.
  To let a friend play, send them to the source code. They need their own disc.

START THE GAME
  ./run.sh

  You can move this folder. After that, make the menu entry again (see below).

YOUR DISC IMAGE
  The game reads your disc image every time it starts. disc-path.txt says
  where it is. If you move the image, write the new path into that file, or
  start the game with:  ./run.sh --game "/path/to/your disc.iso"
  If there is a disc folder here, the game uses the copy in it instead.

SETTINGS, SAVES AND LOGS
  They are not in this folder, so you can make it again without losing them:
    ~/.local/share/mga-remaster/                    settings
    ~/.local/share/mga-remaster/ms0/PSP/SAVEDATA/   saves
    ~/.local/share/mga-remaster/save-backups/       older versions of your saves
    ~/.local/share/mga-remaster/logs/               logs of the last five runs
  F1 opens the settings in the game. F11 switches full screen.
  ./run.sh --help lists some options.
  ./run.sh --diagnostics puts logs and settings in one zip file for a bug report.

MENU ENTRY
  In the source folder:
    tools/package/linux_local_bundle.sh --no-build --install    add it
    tools/package/linux_local_bundle.sh --uninstall             remove it

LICENCES
  The programs this was built from are free software. Their licences and
  authors are in the licenses folder. They do not cover the game itself,
  which belongs to its owners.
