Valis II X68000 Recomp @V2_VERSION@
============================

Mugen Senshi Valis II (Telenet, 1989), the Sharp X68000 version, recompiled
to run natively on Windows. It runs from the disk images of your own copy of
the game, in the rom folder (below).


The disk images
---------------

The game runs from the five floppy disk images of the original game, as DIM
files. They must be in the rom folder, next to valis2.exe:

  valis2.exe
  rom\
    Mugen Senshi Valis II (1989)(Telenet)(Disk 1 of 5)(Disk A).dim
    Mugen Senshi Valis II (1989)(Telenet)(Disk 2 of 5)(Disk B).dim
    Mugen Senshi Valis II (1989)(Telenet)(Disk 3 of 5)(Disk C).dim
    Mugen Senshi Valis II (1989)(Telenet)(Disk 4 of 5)(Disk D).dim
    Mugen Senshi Valis II (1989)(Telenet)(Disk 5 of 5)(Disk E).dim

Then run valis2.exe.

The images this version was made and checked with, 1,261,824 bytes each:

  Disk 1 (Disk A)
    SHA-1    fa208a73a12a44e8dfeb5dfeb55feb670bdb07a4
    SHA-256  27c8db7b599c822d3689421be995f013e8373ec2fbfa7b6201299506111365da
  Disk 2 (Disk B)
    SHA-1    80bb57573970bcac0643ff3c63aa212ea976d5cb
    SHA-256  02f7e931e130db8b4ae6730791f948a15bcd75d103a8abc630cce1046bb0b36f
  Disk 3 (Disk C)
    SHA-1    f35b293e71edde0fc9791a53052bbf1c3f51bd55
    SHA-256  6301adec357af9b54869b30076ce80ee3b42fd3bfedfe5bc8d86165d937c71ad
  Disk 4 (Disk D)
    SHA-1    771f6a34295dbc273d0780139dcac7f590dbbd67
    SHA-256  c6ebab0c71c9b62cac0fb079d9e204a3a483a40f6afe3a347f8564c16d9310c6
  Disk 5 (Disk E)
    SHA-1    bf6161123907e756a671f791705e8a485e71dd42
    SHA-256  096e9c843fc3fe02362c4762f754a8afc99dd794fbb343357d21932790633615

To check them, in Windows PowerShell, from this folder:

  Get-FileHash -Algorithm SHA1 rom\*.dim

The game tells the disks apart by what they hold, not by their names: other
names will do, as long as they end in .dim. The images are only read, never
written: the game's saves go to the save folder.


Files
-----

  rom/              the disk images (above)
  save/             the settings and the games, a folder each (created on
                    the first run)
  valis2.log        what the last session did (to send along with any
                    problem)
  fonts/, lang/     the fonts and the languages of the game's texts
  artwork/          the picture of the start menu
  licenses/         the licences and credits of what the folder holds
  recomplauncher.json
                    how RecompLauncher sets the game up (it puts the disk
                    images in rom\ itself)
