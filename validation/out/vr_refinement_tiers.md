# VR refinement tiers against a level-0 reference (epic #897)

Frames drawn by the backend's render session for fixed headset poses (eye buffer 1024 px, 90 degree field of view, quality 95; reference JPEG 100 at level 0, same pose, look and crop). PSNR (dB) and SSIM are the mean of the two eyes. *frame*: the whole eye buffer; *rect*: the inset's rectangle (36 degrees around the view axis). Depth error in level-0 voxels where both have a sample. Each pose is measured in fresh whole-level and block sessions (nothing cached by the session; the OS file cache is warm). *first ms*: pose to the first frame; *settled ms*: until the frame stopped saying *refining* (the page asks the same pose again); *revisit ms*: the same pose again after another one, the session's block cache warm; *inset ms*: the inset frame, first (region read) and again (region kept). The page waits 600 ms of stillness before it asks for the inset.

## apertif: 661 x 661 x 1218 (3D_Ape-DR1_200426041_AP_B021_HI_image_cube0.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 512.0 MiB; threshold 0.0065, ramps to 0.014; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 45.4 | 0.962 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 500.7 | 500.7 | 42.3 | - | - | 51.5 | 44.6 | 0.962 | 36.6 | 0.756 | 0.2 | 0.2 |
| centre | full | 2 | blocks | 0-2 | 8 | 517.4 | 1 | 702.9 | 702.9 | 178.7 | - | - | 124.1 | 45.4 | 0.970 | 37.1 | 0.796 | 0.5 | 0.9 |
| centre | full | 4 | inset alone | 0 | - | 2045.7 | 1 | - | - | - | 974.6 | 341.9 | 164.9 | - | - | 41.6 | 0.929 | 0.3 | 99.6 |
| centre | full | 4 | inset composited | 0 | - | 2045.7 | 1 | - | - | - | 974.6 | 341.9 | 164.9 | 47.7 | 0.983 | 40.9 | 0.921 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 61.6 | 0.999 | 51.9 | 0.991 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 454.5 | 454.5 | 26.3 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | - | - |
| centre | crop | 3 | blocks + crop | 1 | 1 | 258.5 | 1 | 478.6 | 478.6 | 51.7 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | - | - |
| centre | crop | 4c | inset alone (crop) | 0 | - | 258.9 | 1 | - | - | - | 152.9 | 57.7 | 36.9 | - | - | 49.4 | 0.985 | 0.2 | 0.5 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 258.9 | 1 | - | - | - | 152.9 | 57.7 | 36.9 | 58.9 | 0.998 | 49.2 | 0.985 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 48.3 | 0.980 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 516.5 | 516.5 | 38.6 | - | - | 51.4 | 44.6 | 0.961 | 40.5 | 0.891 | - | - |
| off-centre | full | 2 | blocks | 0-2 | 8 | 517.4 | 2 | 733.2 | 1014.1 | 179.6 | - | - | 126.1 | 45.3 | 0.969 | 41.0 | 0.910 | 0.4 | 0.8 |
| off-centre | full | 4 | inset alone | 0 | - | 1354.6 | 1 | - | - | - | 770.0 | 208.5 | 87.2 | - | - | 44.5 | 0.961 | 0.3 | 78.9 |
| off-centre | full | 4 | inset composited | 0 | - | 1354.6 | 1 | - | - | - | 770.0 | 208.5 | 87.2 | 46.0 | 0.973 | 43.8 | 0.954 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.7 | 0.999 | 53.7 | 0.994 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 468.7 | 468.7 | 31.3 | - | - | 51.4 | 56.0 | 0.997 | 47.2 | 0.976 | - | - |
| off-centre | crop | 3 | blocks + crop | 0-1 | 7 | 625.1 | 2 | 645.6 | 891.1 | 180.7 | - | - | 62.8 | 57.3 | 0.998 | 48.2 | 0.983 | 0.3 | 0.8 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 233.2 | 1 | - | - | - | 132.4 | 50.6 | 27.9 | - | - | 50.4 | 0.989 | 0.2 | 0.5 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 233.2 | 1 | - | - | - | 132.4 | 50.6 | 27.9 | 59.2 | 0.999 | 50.5 | 0.989 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 47.8 | 0.979 | 44.6 | 0.958 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 489.8 | 489.8 | 43.3 | - | - | 51.4 | 38.3 | 0.878 | 34.9 | 0.695 | - | - |
| close-up | full | 2 | blocks | 0-2 | 8 | 517.4 | 2 | 643.9 | 882.2 | 224.7 | - | - | 187.1 | 39.3 | 0.891 | 35.4 | 0.710 | 0.7 | 0.9 |
| close-up | full | 4 | inset alone | 0 | - | 1703.0 | 1 | - | - | - | 843.5 | 339.7 | 196.4 | - | - | 40.1 | 0.914 | 0.3 | 207.7 |
| close-up | full | 4 | inset composited | 0 | - | 1703.0 | 1 | - | - | - | 843.5 | 339.7 | 196.4 | 39.9 | 0.910 | 39.0 | 0.886 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.1 | 1.000 | 55.4 | 0.996 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 475.6 | 475.6 | 33.2 | - | - | 51.4 | 58.8 | 0.999 | 49.1 | 0.986 | - | - |
| close-up | crop | 3 | blocks + crop | 0-1 | 5 | 586.0 | 1 | 699.8 | 699.8 | 113.9 | - | - | 64.4 | 61.9 | 0.999 | 52.1 | 0.993 | 0.2 | 0.5 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 33.1 | 1 | - | - | - | 39.0 | 27.3 | 21.1 | - | - | 52.6 | 0.993 | 0.1 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 33.1 | 1 | - | - | - | 39.0 | 27.3 | 21.1 | 62.3 | 0.999 | 52.6 | 0.993 | - | - |

## apertif-b16: 661 x 661 x 1218 (3D_Ape-DR1_200426041_AP_B021_HI_image_cube0.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 512.0 MiB; threshold 0.0065, ramps to 0.014; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 45.4 | 0.962 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 482.2 | 482.2 | 44.0 | - | - | 51.5 | 44.6 | 0.962 | 36.6 | 0.756 | 0.2 | 0.2 |
| centre | full | 2 | blocks | 0-1 | 16 | 761.2 | 2 | 663.4 | 1141.0 | 353.1 | - | - | 144.3 | 45.6 | 0.971 | 37.1 | 0.797 | 0.5 | 0.9 |
| centre | full | 4 | inset alone | 0 | - | 2045.7 | 1 | - | - | - | 954.8 | 338.0 | 164.9 | - | - | 41.6 | 0.929 | 0.3 | 99.6 |
| centre | full | 4 | inset composited | 0 | - | 2045.7 | 1 | - | - | - | 954.8 | 338.0 | 164.9 | 48.0 | 0.984 | 40.9 | 0.921 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 61.6 | 0.999 | 51.9 | 0.991 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 462.6 | 462.6 | 30.5 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | - | - |
| centre | crop | 3 | blocks + crop | 1 | 1 | 258.5 | 1 | 493.0 | 493.0 | 54.4 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | - | - |
| centre | crop | 4c | inset alone (crop) | 0 | - | 258.9 | 1 | - | - | - | 155.0 | 57.0 | 36.9 | - | - | 49.4 | 0.985 | 0.2 | 0.5 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 258.9 | 1 | - | - | - | 155.0 | 57.0 | 36.9 | 58.9 | 0.998 | 49.2 | 0.985 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 48.3 | 0.980 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 468.8 | 468.8 | 37.4 | - | - | 51.4 | 44.6 | 0.961 | 40.5 | 0.891 | - | - |
| off-centre | full | 2 | blocks | 0-1 | 16 | 761.2 | 2 | 642.5 | 1157.6 | 382.5 | - | - | 148.1 | 45.5 | 0.970 | 41.0 | 0.910 | 0.4 | 0.8 |
| off-centre | full | 4 | inset alone | 0 | - | 1354.6 | 1 | - | - | - | 580.8 | 165.6 | 87.2 | - | - | 44.5 | 0.961 | 0.3 | 78.9 |
| off-centre | full | 4 | inset composited | 0 | - | 1354.6 | 1 | - | - | - | 580.8 | 165.6 | 87.2 | 46.2 | 0.975 | 43.8 | 0.954 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.7 | 0.999 | 53.7 | 0.994 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 461.5 | 461.5 | 24.1 | - | - | 51.4 | 56.0 | 0.997 | 47.2 | 0.976 | - | - |
| off-centre | crop | 3 | blocks + crop | 0-1 | 10 | 758.9 | 2 | 635.0 | 1027.4 | 202.8 | - | - | 71.7 | 58.5 | 0.998 | 49.5 | 0.987 | 0.3 | 0.8 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 233.2 | 1 | - | - | - | 143.1 | 49.1 | 27.9 | - | - | 50.4 | 0.989 | 0.2 | 0.5 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 233.2 | 1 | - | - | - | 143.1 | 49.1 | 27.9 | 59.2 | 0.999 | 50.5 | 0.989 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 47.8 | 0.979 | 44.6 | 0.958 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 473.9 | 473.9 | 43.4 | - | - | 51.4 | 38.3 | 0.878 | 34.9 | 0.695 | - | - |
| close-up | full | 2 | blocks | 0-2 | 10 | 618.9 | 2 | 648.8 | 954.2 | 156.2 | - | - | 187.1 | 39.3 | 0.891 | 35.4 | 0.710 | 0.7 | 0.9 |
| close-up | full | 4 | inset alone | 0 | - | 1703.0 | 1 | - | - | - | 831.1 | 316.7 | 196.4 | - | - | 40.1 | 0.914 | 0.3 | 207.7 |
| close-up | full | 4 | inset composited | 0 | - | 1703.0 | 1 | - | - | - | 831.1 | 316.7 | 196.4 | 39.9 | 0.910 | 39.0 | 0.886 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.1 | 1.000 | 55.4 | 0.996 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 486.3 | 486.3 | 31.0 | - | - | 51.4 | 58.8 | 0.999 | 49.1 | 0.986 | - | - |
| close-up | crop | 3 | blocks + crop | 0-1 | 5 | 586.0 | 1 | 701.4 | 701.4 | 114.7 | - | - | 64.4 | 61.9 | 0.999 | 52.1 | 0.993 | 0.2 | 0.5 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 33.1 | 1 | - | - | - | 37.7 | 26.3 | 21.1 | - | - | 52.6 | 0.993 | 0.1 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 33.1 | 1 | - | - | - | 37.7 | 26.3 | 21.1 | 62.3 | 0.999 | 52.6 | 0.993 | - | - |

## hidisc: 1024 x 1024 x 256 (hidisc_1024x1024x256.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 256.0 MiB; threshold 0.1, ramps to 1.5; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.7 | 0.996 | 44.9 | 0.973 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 354.0 | 354.0 | 32.3 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 |
| centre | full | 2 | blocks | 1 | 1 | 131.0 | 1 | 358.4 | 358.4 | 64.1 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 |
| centre | full | 4 | inset alone | 0 | - | 724.8 | 1 | - | - | - | 347.6 | 114.4 | 249.1 | - | - | 44.4 | 0.970 | 0.2 | 0.5 |
| centre | full | 4 | inset composited | 0 | - | 724.8 | 1 | - | - | - | 347.6 | 114.4 | 249.1 | 52.9 | 0.996 | 44.4 | 0.972 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.5 | 0.998 | 45.8 | 0.980 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 351.0 | 351.0 | 30.5 | - | - | 227.0 | 51.4 | 0.997 | 41.7 | 0.971 | 0.3 | 1.1 |
| centre | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 516.1 | 516.1 | 152.9 | - | - | 241.5 | 53.7 | 0.998 | 44.0 | 0.977 | 0.1 | 1.1 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 131.0 | 1 | - | - | - | 96.4 | 41.5 | 221.8 | - | - | 45.0 | 0.976 | 0.2 | 0.5 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 131.0 | 1 | - | - | - | 96.4 | 41.5 | 221.8 | 54.8 | 0.998 | 45.1 | 0.978 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.5 | 0.996 | 48.8 | 0.988 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 357.3 | 357.3 | 27.2 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 |
| off-centre | full | 2 | blocks | 1 | 1 | 131.0 | 1 | 347.8 | 347.8 | 55.8 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 |
| off-centre | full | 4 | inset alone | 0 | - | 470.7 | 1 | - | - | - | 231.2 | 80.7 | 112.3 | - | - | 47.0 | 0.985 | 0.2 | 0.5 |
| off-centre | full | 4 | inset composited | 0 | - | 470.7 | 1 | - | - | - | 231.2 | 80.7 | 112.3 | 50.9 | 0.995 | 47.7 | 0.988 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.999 | 49.7 | 0.990 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 350.1 | 350.1 | 26.3 | - | - | 131.2 | 55.2 | 0.998 | 46.1 | 0.987 | 0.4 | 1.1 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 3 | 295.1 | 1 | 458.6 | 458.6 | 88.3 | - | - | 135.4 | 55.9 | 0.998 | 46.8 | 0.987 | 0.4 | 1.2 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 118.0 | 1 | - | - | - | 78.2 | 30.9 | 87.3 | - | - | 47.4 | 0.987 | 0.2 | 0.5 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 118.0 | 1 | - | - | - | 78.2 | 30.9 | 87.3 | 57.4 | 0.999 | 48.5 | 0.989 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 50.1 | 0.991 | 45.0 | 0.976 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 375.0 | 375.0 | 45.1 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 |
| close-up | full | 2 | blocks | 1 | 1 | 131.0 | 1 | 368.9 | 368.9 | 80.9 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 |
| close-up | full | 4 | inset alone | 0 | - | 221.5 | 1 | - | - | - | 157.0 | 81.4 | 409.1 | - | - | 43.3 | 0.969 | 0.2 | 0.5 |
| close-up | full | 4 | inset composited | 0 | - | 221.5 | 1 | - | - | - | 157.0 | 81.4 | 409.1 | 46.5 | 0.984 | 43.4 | 0.971 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.5 | 0.999 | 47.9 | 0.988 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 363.1 | 363.1 | 36.1 | - | - | 240.8 | 50.2 | 0.997 | 40.6 | 0.977 | 0.3 | 0.9 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 511.2 | 511.2 | 105.6 | - | - | 245.2 | 54.9 | 0.998 | 45.2 | 0.987 | 0.1 | 0.4 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 17.1 | 1 | - | - | - | 29.7 | 23.6 | 204.6 | - | - | 46.0 | 0.985 | 0.1 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 17.1 | 1 | - | - | - | 29.7 | 23.6 | 204.6 | 55.9 | 0.998 | 46.3 | 0.986 | - | - |

## hidisc-b16: 1024 x 1024 x 256 (hidisc_1024x1024x256.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 256.0 MiB; threshold 0.1, ramps to 1.5; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.7 | 0.996 | 44.9 | 0.973 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 361.3 | 361.3 | 33.5 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 |
| centre | full | 2 | blocks | 1 | 1 | 131.0 | 1 | 353.4 | 353.4 | 62.0 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 |
| centre | full | 4 | inset alone | 0 | - | 724.8 | 1 | - | - | - | 345.0 | 114.1 | 249.1 | - | - | 44.4 | 0.970 | 0.2 | 0.5 |
| centre | full | 4 | inset composited | 0 | - | 724.8 | 1 | - | - | - | 345.0 | 114.1 | 249.1 | 52.9 | 0.996 | 44.4 | 0.972 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.5 | 0.998 | 45.8 | 0.980 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 351.7 | 351.7 | 28.6 | - | - | 227.0 | 51.4 | 0.997 | 41.7 | 0.971 | 0.3 | 1.1 |
| centre | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 521.2 | 521.2 | 157.4 | - | - | 241.5 | 53.7 | 0.998 | 44.0 | 0.977 | 0.1 | 1.1 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 131.0 | 1 | - | - | - | 97.6 | 41.4 | 221.8 | - | - | 45.0 | 0.976 | 0.2 | 0.5 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 131.0 | 1 | - | - | - | 97.6 | 41.4 | 221.8 | 54.8 | 0.998 | 45.1 | 0.978 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.5 | 0.996 | 48.8 | 0.988 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 357.8 | 357.8 | 33.9 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 |
| off-centre | full | 2 | blocks | 1 | 1 | 131.0 | 1 | 346.1 | 346.1 | 62.5 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 |
| off-centre | full | 4 | inset alone | 0 | - | 470.7 | 1 | - | - | - | 232.3 | 81.7 | 112.3 | - | - | 47.0 | 0.985 | 0.2 | 0.5 |
| off-centre | full | 4 | inset composited | 0 | - | 470.7 | 1 | - | - | - | 232.3 | 81.7 | 112.3 | 50.9 | 0.995 | 47.7 | 0.988 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.999 | 49.7 | 0.990 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 349.0 | 349.0 | 25.1 | - | - | 131.2 | 55.2 | 0.998 | 46.1 | 0.987 | 0.4 | 1.1 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 3 | 295.1 | 1 | 457.9 | 457.9 | 92.5 | - | - | 135.4 | 55.9 | 0.998 | 46.8 | 0.987 | 0.4 | 1.2 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 118.0 | 1 | - | - | - | 79.0 | 31.1 | 87.3 | - | - | 47.4 | 0.987 | 0.2 | 0.5 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 118.0 | 1 | - | - | - | 79.0 | 31.1 | 87.3 | 57.4 | 0.999 | 48.5 | 0.989 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 50.1 | 0.991 | 45.0 | 0.976 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 368.8 | 368.8 | 52.0 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 |
| close-up | full | 2 | blocks | 1 | 1 | 131.0 | 1 | 359.2 | 359.2 | 99.0 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 |
| close-up | full | 4 | inset alone | 0 | - | 221.5 | 1 | - | - | - | 156.5 | 82.1 | 409.1 | - | - | 43.3 | 0.969 | 0.2 | 0.5 |
| close-up | full | 4 | inset composited | 0 | - | 221.5 | 1 | - | - | - | 156.5 | 82.1 | 409.1 | 46.5 | 0.984 | 43.4 | 0.971 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.5 | 0.999 | 47.9 | 0.988 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 354.4 | 354.4 | 42.2 | - | - | 240.8 | 50.2 | 0.997 | 40.6 | 0.977 | 0.3 | 0.9 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 562.7 | 562.7 | 122.3 | - | - | 245.2 | 54.9 | 0.998 | 45.2 | 0.987 | 0.1 | 0.4 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 17.1 | 1 | - | - | - | 119.9 | 56.1 | 204.6 | - | - | 46.0 | 0.985 | 0.1 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 17.1 | 1 | - | - | - | 119.9 | 56.1 | 204.6 | 55.9 | 0.998 | 46.3 | 0.986 | - | - |

## large: 2000 x 2000 x 520 (large_2000x2000x520.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048.0 MiB; threshold 5, ramps to 15; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.7 | 0.999 | 50.0 | 0.995 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 1286.4 | 1286.4 | 35.2 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 |
| centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 1504.6 | 1504.6 | 69.6 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 |
| centre | full | 4 | inset alone | 1 | - | 709.2 | 1 | - | - | - | 457.6 | 102.7 | 61.4 | - | - | 39.6 | 0.970 | 0.5 | 2.4 |
| centre | full | 4 | inset composited | 1 | - | 709.2 | 1 | - | - | - | 457.6 | 102.7 | 61.4 | 46.6 | 0.995 | 39.9 | 0.971 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 60.2 | 1.000 | 50.8 | 0.996 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 970.7 | 970.7 | 26.9 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 925.1 | 925.1 | 54.4 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 1003.5 | 1 | - | - | - | 514.7 | 99.1 | 59.5 | - | - | 47.6 | 0.993 | 0.2 | 0.6 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 1003.5 | 1 | - | - | - | 514.7 | 99.1 | 59.5 | 56.7 | 0.999 | 47.8 | 0.993 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.9 | 0.999 | 59.1 | 0.999 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 991.6 | 991.6 | 33.7 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 |
| off-centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 964.2 | 964.2 | 64.2 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 |
| off-centre | full | 4 | inset alone | 0 | - | 3496.7 | 1 | - | - | - | 2400.2 | 196.3 | 17.0 | - | - | 57.3 | 0.999 | 0.3 | 0.9 |
| off-centre | full | 4 | inset composited | 0 | - | 3496.7 | 1 | - | - | - | 2400.2 | 196.3 | 17.0 | 45.7 | 0.994 | 55.8 | 0.999 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 68.0 | 1.000 | 59.8 | 0.999 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 961.4 | 961.4 | 25.2 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.7 |
| off-centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 924.4 | 924.4 | 52.3 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.7 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 903.3 | 1 | - | - | - | 402.5 | 80.2 | 14.7 | - | - | 57.9 | 0.999 | 0.3 | 0.9 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 903.3 | 1 | - | - | - | 402.5 | 80.2 | 14.7 | 63.6 | 1.000 | 57.0 | 0.999 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 51.6 | 0.997 | 51.5 | 0.996 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 1005.6 | 1005.6 | 41.5 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.8 | 3.7 |
| close-up | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 934.1 | 934.1 | 83.5 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.8 | 3.7 |
| close-up | full | 4 | inset alone | 0 | - | 1634.9 | 1 | - | - | - | 733.9 | 178.9 | 60.7 | - | - | 50.2 | 0.995 | 0.2 | 0.5 |
| close-up | full | 4 | inset composited | 0 | - | 1634.9 | 1 | - | - | - | 733.9 | 178.9 | 60.7 | 41.0 | 0.976 | 47.8 | 0.991 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.4 | 1.000 | 53.7 | 0.998 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 983.8 | 983.8 | 37.2 | - | - | 79.3 | 52.1 | 0.998 | 43.1 | 0.986 | 0.6 | 4.2 |
| close-up | crop | 3 | blocks + crop | 0-1 | 8 | 1527.5 | 2 | 1109.3 | 1460.0 | 255.0 | - | - | 82.4 | 53.5 | 0.999 | 43.9 | 0.988 | 0.7 | 4.2 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 126.9 | 1 | - | - | - | 76.2 | 37.1 | 38.0 | - | - | 52.7 | 0.997 | 0.2 | 0.6 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 126.9 | 1 | - | - | - | 76.2 | 37.1 | 38.0 | 61.6 | 1.000 | 52.8 | 0.997 | - | - |

## large-b32: 2000 x 2000 x 520 (large_2000x2000x520.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048.0 MiB; threshold 5, ramps to 15; VISIVO_XR_MAX_BLOCKS=32; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.7 | 0.999 | 50.0 | 0.995 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 992.8 | 992.8 | 35.1 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 |
| centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 1388.5 | 1388.5 | 70.2 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 |
| centre | full | 4 | inset alone | 1 | - | 709.2 | 1 | - | - | - | 707.2 | 101.9 | 61.4 | - | - | 39.6 | 0.970 | 0.5 | 2.4 |
| centre | full | 4 | inset composited | 1 | - | 709.2 | 1 | - | - | - | 707.2 | 101.9 | 61.4 | 46.6 | 0.995 | 39.9 | 0.971 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 60.2 | 1.000 | 50.8 | 0.996 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 976.7 | 976.7 | 26.1 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 931.8 | 931.8 | 52.3 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 1003.5 | 1 | - | - | - | 516.0 | 101.3 | 59.5 | - | - | 47.6 | 0.993 | 0.2 | 0.6 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 1003.5 | 1 | - | - | - | 516.0 | 101.3 | 59.5 | 56.7 | 0.999 | 47.8 | 0.993 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.9 | 0.999 | 59.1 | 0.999 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 971.4 | 971.4 | 32.2 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 |
| off-centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 964.1 | 964.1 | 64.5 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 |
| off-centre | full | 4 | inset alone | 0 | - | 3496.7 | 1 | - | - | - | 2267.2 | 198.6 | 17.0 | - | - | 57.3 | 0.999 | 0.3 | 0.9 |
| off-centre | full | 4 | inset composited | 0 | - | 3496.7 | 1 | - | - | - | 2267.2 | 198.6 | 17.0 | 45.7 | 0.994 | 55.8 | 0.999 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 68.0 | 1.000 | 59.8 | 0.999 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 969.7 | 969.7 | 49.2 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.7 |
| off-centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 934.9 | 934.9 | 439.6 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.7 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 903.3 | 1 | - | - | - | 389.3 | 75.9 | 14.7 | - | - | 57.9 | 0.999 | 0.3 | 0.9 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 903.3 | 1 | - | - | - | 389.3 | 75.9 | 14.7 | 63.6 | 1.000 | 57.0 | 0.999 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 51.6 | 0.997 | 51.5 | 0.996 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 980.8 | 980.8 | 42.1 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.8 | 3.7 |
| close-up | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 945.4 | 945.4 | 84.9 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.8 | 3.7 |
| close-up | full | 4 | inset alone | 0 | - | 1634.9 | 1 | - | - | - | 720.7 | 180.9 | 60.7 | - | - | 50.2 | 0.995 | 0.2 | 0.5 |
| close-up | full | 4 | inset composited | 0 | - | 1634.9 | 1 | - | - | - | 720.7 | 180.9 | 60.7 | 41.0 | 0.976 | 47.8 | 0.991 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.4 | 1.000 | 53.7 | 0.998 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 968.4 | 968.4 | 33.4 | - | - | 79.3 | 52.1 | 0.998 | 43.1 | 0.986 | 0.6 | 4.2 |
| close-up | crop | 3 | blocks + crop | 0 | 18 | 2182.7 | 3 | 1093.3 | 2032.1 | 591.4 | - | - | 88.0 | 61.5 | 1.000 | 52.8 | 0.997 | 0.4 | 0.9 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 126.9 | 1 | - | - | - | 75.1 | 35.3 | 38.0 | - | - | 52.7 | 0.997 | 0.2 | 0.6 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 126.9 | 1 | - | - | - | 75.1 | 35.3 | 38.0 | 61.6 | 1.000 | 52.9 | 0.997 | - | - |

## multiscale: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048.0 MiB; threshold 0.1, ramps to 1; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 694.7 | 694.7 | 64.7 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 39.1 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 623.1 | 623.1 | 134.5 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 39.1 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 235.3 | 86.5 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 38.1 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 235.3 | 86.5 | 322.1 | 37.1 | 0.957 | 35.2 | 0.930 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 597.9 | 597.9 | 39.4 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 783.8 | 1151.3 | 193.9 | - | - | 204.2 | 54.9 | 0.996 | 45.7 | 0.970 | 0.2 | 0.8 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 294.1 | 120.5 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 294.1 | 120.5 | 130.2 | 54.9 | 0.997 | 45.8 | 0.972 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 634.3 | 634.3 | 58.7 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.4 | 27.6 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 604.0 | 604.0 | 114.2 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.4 | 27.6 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 960.9 | 262.6 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 960.9 | 262.6 | 210.5 | 38.9 | 0.970 | 42.8 | 0.962 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 597.4 | 597.4 | 36.8 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.7 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 744.6 | 1115.3 | 194.3 | - | - | 140.9 | 56.3 | 0.997 | 47.3 | 0.978 | 0.3 | 1.0 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 247.5 | 89.8 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 247.5 | 89.8 | 82.2 | 56.1 | 0.997 | 47.0 | 0.978 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 617.3 | 617.3 | 66.8 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 253.9 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 602.5 | 602.5 | 133.0 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 253.9 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 833.6 | 261.5 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 3.1 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 833.6 | 261.5 | 181.0 | 34.6 | 0.922 | 43.6 | 0.968 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 587.7 | 587.7 | 33.2 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.9 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 759.4 | 1114.4 | 167.4 | - | - | 83.0 | 61.8 | 0.999 | 52.4 | 0.993 | 0.3 | 0.7 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 67.5 | 41.3 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 67.5 | 41.3 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - |

## multiscale-b16: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048.0 MiB; threshold 0.1, ramps to 1; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 609.1 | 609.1 | 59.4 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 39.1 |
| centre | full | 2 | blocks | 0-1 | 15 | 1500.7 | 2 | 755.5 | 1498.6 | 428.2 | - | - | 1572.8 | 38.5 | 0.967 | 35.7 | 0.937 | 0.3 | 28.2 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 200.9 | 75.0 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 38.1 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 200.9 | 75.0 | 322.1 | 38.5 | 0.966 | 35.3 | 0.933 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 590.7 | 590.7 | 39.0 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 739.2 | 1078.8 | 191.0 | - | - | 204.2 | 54.9 | 0.996 | 45.7 | 0.970 | 0.2 | 0.8 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 293.1 | 116.2 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 293.1 | 116.2 | 130.2 | 54.9 | 0.997 | 45.8 | 0.972 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 601.8 | 601.8 | 54.9 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.4 | 27.6 |
| off-centre | full | 2 | blocks | 0-1 | 15 | 1500.7 | 2 | 757.0 | 1501.6 | 395.7 | - | - | 1175.9 | 39.5 | 0.972 | 36.8 | 0.940 | 2.5 | 27.5 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 915.4 | 290.5 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 915.4 | 290.5 | 210.5 | 40.3 | 0.974 | 42.9 | 0.963 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 595.8 | 595.8 | 37.2 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.7 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 752.1 | 1121.4 | 192.6 | - | - | 140.9 | 56.3 | 0.997 | 47.3 | 0.978 | 0.3 | 1.0 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 243.5 | 89.6 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 243.5 | 89.6 | 82.2 | 56.1 | 0.997 | 47.0 | 0.978 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 606.1 | 606.1 | 67.1 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 253.9 |
| close-up | full | 2 | blocks | 0-1 | 15 | 1500.7 | 2 | 772.2 | 1552.8 | 495.9 | - | - | 1648.3 | 37.6 | 0.953 | 39.8 | 0.959 | 0.6 | 81.6 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 804.0 | 254.1 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 3.1 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 804.0 | 254.1 | 181.0 | 37.8 | 0.954 | 43.7 | 0.969 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 578.9 | 578.9 | 41.8 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.9 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 846.2 | 846.2 | 151.7 | - | - | 83.0 | 61.8 | 0.999 | 52.4 | 0.993 | 0.3 | 0.7 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 70.2 | 44.7 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 70.2 | 44.7 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - |

## multiscale-eye1680: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048.0 MiB; threshold 0.1, ramps to 1; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 49.4 | 0.988 | 45.8 | 0.975 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 667.8 | 667.8 | 124.8 | - | - | 3699.8 | 37.0 | 0.959 | 35.1 | 0.930 | 1.1 | 39.1 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 661.7 | 661.7 | 251.9 | - | - | 3699.8 | 37.0 | 0.959 | 35.1 | 0.930 | 1.1 | 39.1 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 317.6 | 162.2 | 800.6 | - | - | 35.0 | 0.928 | 0.5 | 38.2 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 317.6 | 162.2 | 800.6 | 37.0 | 0.959 | 35.1 | 0.931 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.2 | 0.998 | 48.1 | 0.983 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 614.4 | 614.4 | 78.9 | - | - | 423.4 | 49.5 | 0.996 | 41.0 | 0.973 | 0.6 | 5.3 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 763.5 | 1209.6 | 384.8 | - | - | 475.2 | 56.9 | 0.998 | 47.8 | 0.983 | 0.3 | 0.8 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 391.9 | 227.5 | 293.7 | - | - | 47.1 | 0.982 | 0.2 | 0.6 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 391.9 | 227.5 | 293.7 | 56.7 | 0.998 | 47.6 | 0.983 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 49.9 | 0.989 | 46.3 | 0.975 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 652.8 | 652.8 | 113.2 | - | - | 2752.8 | 38.3 | 0.971 | 36.8 | 0.948 | 2.4 | 28.0 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 635.8 | 635.8 | 224.2 | - | - | 2752.8 | 38.3 | 0.971 | 36.8 | 0.948 | 2.4 | 28.0 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 1174.7 | 517.2 | 491.9 | - | - | 45.1 | 0.973 | 0.3 | 5.2 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 1174.7 | 517.2 | 491.9 | 38.9 | 0.973 | 43.7 | 0.973 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.998 | 49.6 | 0.987 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 615.6 | 615.6 | 73.1 | - | - | 296.8 | 52.5 | 0.998 | 43.7 | 0.983 | 0.7 | 6.8 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 763.3 | 1200.8 | 379.0 | - | - | 322.0 | 58.5 | 0.998 | 49.4 | 0.987 | 0.3 | 1.0 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 310.7 | 174.7 | 178.1 | - | - | 48.3 | 0.986 | 0.2 | 0.8 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 310.7 | 174.7 | 178.1 | 57.9 | 0.998 | 48.8 | 0.987 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.7 | 0.986 | 47.6 | 0.982 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 683.7 | 683.7 | 145.6 | - | - | 3365.1 | 34.5 | 0.925 | 39.5 | 0.964 | 0.6 | 253.2 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 672.7 | 672.7 | 288.3 | - | - | 3365.1 | 34.5 | 0.925 | 39.5 | 0.964 | 0.6 | 253.2 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 1114.6 | 554.8 | 415.9 | - | - | 46.6 | 0.980 | 0.3 | 3.1 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 1114.6 | 554.8 | 415.9 | 34.6 | 0.927 | 44.7 | 0.979 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.0 | 1.000 | 55.5 | 0.997 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 626.8 | 626.8 | 89.2 | - | - | 197.4 | 54.8 | 0.999 | 45.4 | 0.995 | 0.4 | 2.9 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 780.5 | 1217.6 | 369.0 | - | - | 201.7 | 64.6 | 1.000 | 55.1 | 0.997 | 0.3 | 0.7 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 114.2 | 89.8 | 78.1 | - | - | 54.7 | 0.996 | 0.2 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 114.2 | 89.8 | 78.1 | 64.5 | 1.000 | 55.0 | 0.997 | - | - |

## multiscale-n128b24: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048.0 MiB; threshold 0.1, ramps to 1; VISIVO_RENDER_OOC_NODE=128 VISIVO_XR_MAX_BLOCKS=24; OS cache warm (the cube and its pyramid were just written or read).

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 632.8 | 632.8 | 59.6 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 39.1 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 626.0 | 626.0 | 113.7 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 39.1 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 226.1 | 83.3 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 38.1 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 226.1 | 83.3 | 322.1 | 37.1 | 0.957 | 35.2 | 0.930 | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 593.2 | 593.2 | 35.5 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 |
| centre | crop | 3 | blocks + crop | 0-1 | 22 | 702.4 | 1 | 812.8 | 812.8 | 476.7 | - | - | 197.1 | 51.7 | 0.996 | 42.5 | 0.967 | 0.4 | 2.2 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 301.8 | 125.6 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 301.8 | 125.6 | 130.2 | 53.7 | 0.996 | 44.9 | 0.971 | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 625.4 | 625.4 | 55.0 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.4 | 27.6 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 599.3 | 599.3 | 104.9 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.4 | 27.6 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 971.7 | 269.8 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 971.7 | 269.8 | 210.5 | 38.9 | 0.970 | 42.8 | 0.962 | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 613.3 | 613.3 | 36.9 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.7 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 22 | 702.4 | 1 | 799.5 | 799.5 | 384.0 | - | - | 136.0 | 53.0 | 0.997 | 43.9 | 0.976 | 0.6 | 7.0 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 254.7 | 99.1 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 254.7 | 99.1 | 82.2 | 55.2 | 0.997 | 46.7 | 0.978 | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 603.1 | 603.1 | 64.9 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 253.9 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 602.5 | 602.5 | 134.2 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 253.9 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 819.6 | 241.7 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 3.1 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 819.6 | 241.7 | 181.0 | 34.6 | 0.922 | 43.6 | 0.968 | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 579.8 | 579.8 | 43.4 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.9 |
| close-up | crop | 3 | blocks + crop | 0-1 | 24 | 719.2 | 1 | 793.1 | 793.1 | 377.3 | - | - | 82.7 | 60.0 | 0.999 | 50.5 | 0.993 | 0.2 | 1.1 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 62.2 | 43.1 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 62.2 | 43.1 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - |

