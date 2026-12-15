# VR refinement tiers against a level-0 reference (epic #897)

Frames drawn by the backend's render session for fixed headset poses (eye buffer 1024 px, 90 degree field of view, quality 95; reference JPEG 100 at level 0, same pose, look and crop). PSNR (dB) and SSIM are the mean of the two eyes. *frame*: the whole eye buffer; *rect*: the inset's rectangle (36 degrees around the view axis). Depth error in level-0 voxels where both frames have a sample, both eyes pooled; *depth missing*: the share of the reference's samples the frame lacks; *depth n*: samples compared; "no depth" where fewer than 200 samples were compared or more than 50% are missing. Each pose is measured in fresh whole-level and block sessions (nothing cached by the session; the OS file cache is warm). *first ms*: pose to the first frame; *settled ms*: until the frame stopped saying *refining* (the page asks the same pose again); *revisit ms*: the same pose again after another one, the session's block cache warm; *inset ms*: the inset frame, first (region read) and again (region kept). The page waits 600 ms of stillness before it asks for the inset. Timings were taken on a machine that was not otherwise idle (load average in each section).

## Headline: PSNR (dB) in the inset rectangle

Mean of the three poses; each cell is absolute, so a gain is the difference of two cells of the same row (the full views and the crops have different baselines). *inset composited* is what the page shows (the feathered inset over the tier-1 frame); *inset alone* is the CPU marcher's rectangle, hard-edged. The floor column is the level-0 frame itself at JPEG 95 against the JPEG 100 reference: the score of a perfect tier, not a bound (another JPEG encoding can land a little higher). Only poses whose inset was served as tier 2 enter a row.

Backend defaults (2 GiB GPU budget unless the cube's section says otherwise, 8 blocks, 256-voxel nodes, 1024 px eyes):

| run | view | whole level | blocks | inset composited | inset alone | level 0, JPEG 95 (floor) | insets tier 2 (first / again) |
|---|---|---|---|---|---|---|---|
| apertif | full | 37.3 | 37.8 | 41.2 | 42.1 | 46.1 | 3/3 / 3/3 |
| apertif | crop | 47.3 | 48.8 | 50.7 | 50.8 | 53.7 | 3/3 / 3/3 |
| hcg44 | full | 47.8 | 54.6 | 55.8 | 55.1 | 56.2 | 3/3 / 3/3 |
| hcg44 | crop | 51.3 | 58.9 | 58.8 | 58.6 | 59.7 | 3/3 / 3/3 |
| hidisc | full | 41.9 | 42.5 | 45.4 | 44.9 | 46.3 | 3/3 / 3/3 |
| hidisc | crop | 42.8 | 46.0 | 47.0 | 46.1 | 47.8 | 3/3 / 3/3 |
| large | full | 42.9 | 42.9 | 47.9 | 49.0 | 53.5 | 3/3 / 3/3 |
| large | crop | 44.4 | 44.7 | 52.6 | 52.7 | 54.8 | 3/3 / 3/3 |
| multiscale | full | 37.0 | 37.0 | 40.5 | 41.0 | 44.9 | 3/3 / 3/3 |
| multiscale | crop | 43.0 | 48.5 | 48.4 | 47.9 | 48.7 | 3/3 / 3/3 |

Other settings (the variables are in each cube's section):

| run | view | whole level | blocks | inset composited | inset alone | level 0, JPEG 95 (floor) | insets tier 2 (first / again) |
|---|---|---|---|---|---|---|---|
| apertif-b16 | full | 37.3 | 37.8 | 41.2 | 42.1 | 46.1 | 3/3 / 3/3 |
| apertif-b16 | crop | 47.3 | 49.8 | 50.8 | 50.8 | 53.7 | 3/3 / 3/3 |
| hidisc-b16 | full | 41.9 | 43.7 | 45.7 | 44.9 | 46.3 | 3/3 / 3/3 |
| hidisc-b16 | crop | 42.8 | 46.0 | 47.0 | 46.1 | 47.8 | 3/3 / 3/3 |
| large-b32 | full | 42.9 | 43.3 | 48.8 | 49.0 | 53.5 | 3/3 / 3/3 |
| large-b32 | crop | 44.4 | 47.7 | 52.6 | 52.7 | 54.8 | 3/3 / 3/3 |
| multiscale-b16 | full | 37.0 | 38.6 | 40.9 | 41.0 | 44.9 | 3/3 / 3/3 |
| multiscale-b16 | crop | 43.0 | 48.5 | 48.4 | 47.9 | 48.7 | 3/3 / 3/3 |
| multiscale-eye1680 | full | 37.1 | 37.1 | 41.2 | 42.3 | 46.6 | 3/3 / 3/3 |
| multiscale-eye1680 | crop | 43.4 | 50.8 | 50.5 | 50.1 | 51.1 | 3/3 / 3/3 |
| multiscale-n128b24 | full | 37.0 | 37.0 | 40.5 | 41.0 | 44.9 | 3/3 / 3/3 |
| multiscale-n128b24 | crop | 43.0 | 45.8 | 48.2 | 47.9 | 48.7 | 3/3 / 3/3 |

## Depth error against the level-0 depth

Median over the views of each view's median / 95th percentile |error| in level-0 voxels, then the range of the share of the reference's samples the frame lacks (views with fewer than 200 samples or over 50% missing have no depth).

| run | Whole level | Blocks | Inset alone |
|---|---|---|---|
| apertif | no depth, 100 % missing | 0.207 / 0.585, 32 to 100 % missing (no depth in 5 of 6) | 0.222 / 37.7, 27 to 32 % missing |
| hcg44 | 0.32 / 1.04, 18 to 40 % missing | 0.057 / 0.177, 0 to 13 % missing | 0.175 / 0.476, 1 to 2 % missing |
| hidisc | 0.35 / 1.09, 2 to 8 % missing | 0.188 / 0.971, 1 to 7 % missing | 0.165 / 0.456, 0 to 1 % missing |
| large | 0.652 / 3.73, 11 to 30 % missing | 0.655 / 3.73, 11 to 30 % missing | 0.229 / 0.742, 1 to 12 % missing |
| multiscale | 0.647 / 16.7, 8 to 24 % missing | 0.48 / 13.9, 1 to 24 % missing | 0.254 / 1.81, 1 to 9 % missing |

## apertif: 661 x 661 x 1218 (3D_Ape-DR1_200426041_AP_B021_HI_image_cube0.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 512 MiB; threshold 0.0065, ramps to 0.014; OS cache warm (the cube and its pyramid were just written or read); load average 5.5 at the start, 8.3 at the end.

The whole-level frame has a first hit in under 0.01 % of its pixels (the depth is valid, `depth_unavailable` is null; there is nothing to hit), so it has no depth: centre full; centre crop; off-centre full; off-centre crop; close-up full; close-up crop.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 45.4 | 0.962 | 0.0 | 0.0 | 0 | 28029 |
| centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 703.1 | 703.1 | 52.1 | - | - | 51.5 | 44.6 | 0.962 | 36.6 | 0.756 | no depth | no depth | 100 | 1 |
| centre | full | 2 | blocks | 0-2 | 8 | 517.4 | 2 | 865.1 | 1192.8 | 250.5 | - | - | 124.1 | 45.4 | 0.970 | 37.1 | 0.796 | no depth | no depth | 85 | 4092 |
| centre | full | 4 | inset alone | 0 | - | 2045.7 | 1 | - | - | - | 1552.0 | 775.4 | 164.9 | - | - | 41.6 | 0.929 | 0.3 | 94.7 | 27 | 20490 |
| centre | full | 4 | inset composited | 0 | - | 2045.7 | 1 | - | - | - | 1552.0 | 775.4 | 164.9 | 47.7 | 0.983 | 40.9 | 0.921 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 61.6 | 0.999 | 51.9 | 0.991 | 0.0 | 0.0 | 0 | 4149 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 650.7 | 650.7 | 41.7 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | no depth | no depth | 100 | 0 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 258.5 | 1 | 654.0 | 654.0 | 81.6 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | no depth | no depth | 100 | 0 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 258.9 | 1 | - | - | - | 227.7 | 129.8 | 36.9 | - | - | 49.4 | 0.985 | 0.2 | 0.5 | 30 | 2912 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 258.9 | 1 | - | - | - | 227.7 | 129.8 | 36.9 | 58.9 | 0.998 | 49.2 | 0.985 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 48.3 | 0.980 | 0.0 | 0.0 | 0 | 13163 |
| off-centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 644.6 | 644.6 | 45.6 | - | - | 51.4 | 44.6 | 0.961 | 40.5 | 0.891 | no depth | no depth | 100 | 0 |
| off-centre | full | 2 | blocks | 0-2 | 8 | 517.4 | 1 | 939.6 | 939.6 | 260.4 | - | - | 126.1 | 45.3 | 0.969 | 41.0 | 0.910 | no depth | no depth | 83 | 2234 |
| off-centre | full | 4 | inset alone | 0 | - | 1354.6 | 1 | - | - | - | 856.8 | 311.7 | 87.2 | - | - | 44.5 | 0.961 | 0.3 | 74.9 | 29 | 9411 |
| off-centre | full | 4 | inset composited | 0 | - | 1354.6 | 1 | - | - | - | 856.8 | 311.7 | 87.2 | 46.0 | 0.973 | 43.8 | 0.954 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.7 | 0.999 | 53.7 | 0.994 | 0.0 | 0.0 | 0 | 2848 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 571.6 | 571.6 | 33.4 | - | - | 51.4 | 56.0 | 0.997 | 47.2 | 0.976 | no depth | no depth | 100 | 0 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 7 | 625.1 | 2 | 766.4 | 1066.4 | 218.3 | - | - | 62.8 | 57.3 | 0.998 | 48.2 | 0.983 | no depth | no depth | 73 | 780 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 233.2 | 1 | - | - | - | 152.4 | 55.5 | 27.9 | - | - | 50.4 | 0.989 | 0.2 | 0.5 | 30 | 1982 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 233.2 | 1 | - | - | - | 152.4 | 55.5 | 27.9 | 59.2 | 0.999 | 50.5 | 0.989 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 47.8 | 0.979 | 44.6 | 0.958 | 0.0 | 0.0 | 0 | 38307 |
| close-up | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 453.6 | 453.6 | 37.6 | - | - | 51.4 | 38.3 | 0.878 | 34.9 | 0.695 | no depth | no depth | 100 | 0 |
| close-up | full | 2 | blocks | 0-2 | 8 | 517.4 | 1 | 707.8 | 707.8 | 233.3 | - | - | 187.1 | 39.3 | 0.891 | 35.4 | 0.710 | no depth | no depth | 91 | 3589 |
| close-up | full | 4 | inset alone | 0 | - | 1703.0 | 1 | - | - | - | 841.2 | 335.8 | 196.4 | - | - | 40.1 | 0.914 | 0.3 | 207.4 | 27 | 27899 |
| close-up | full | 4 | inset composited | 0 | - | 1703.0 | 1 | - | - | - | 841.2 | 335.8 | 196.4 | 39.9 | 0.910 | 39.0 | 0.886 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.1 | 1.000 | 55.4 | 0.996 | 0.0 | 0.0 | 0 | 1908 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 447.8 | 447.8 | 36.5 | - | - | 51.4 | 58.8 | 0.999 | 49.1 | 0.986 | no depth | no depth | 100 | 0 |
| close-up | crop | 3 | blocks + crop | 0-1 | 8 | 725.4 | 2 | 604.8 | 916.3 | 219.7 | - | - | 65.7 | 62.4 | 0.999 | 52.6 | 0.993 | 0.2 | 0.6 | 32 | 1299 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 33.1 | 1 | - | - | - | 38.3 | 25.1 | 21.1 | - | - | 52.6 | 0.993 | 0.1 | 0.4 | 32 | 1293 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 33.1 | 1 | - | - | - | 38.3 | 25.1 | 21.1 | 62.3 | 0.999 | 52.6 | 0.993 | - | - | - | - |

## apertif-b16: 661 x 661 x 1218 (3D_Ape-DR1_200426041_AP_B021_HI_image_cube0.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 512 MiB; threshold 0.0065, ramps to 0.014; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read); load average 4.7 at the start, 4.9 at the end.

The whole-level frame has a first hit in under 0.01 % of its pixels (the depth is valid, `depth_unavailable` is null; there is nothing to hit), so it has no depth: centre full; centre crop; off-centre full; off-centre crop; close-up full; close-up crop.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 45.4 | 0.962 | 0.0 | 0.0 | 0 | 28029 |
| centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 649.8 | 649.8 | 47.4 | - | - | 51.5 | 44.6 | 0.962 | 36.6 | 0.756 | no depth | no depth | 100 | 1 |
| centre | full | 2 | blocks | 0-1 | 16 | 761.2 | 2 | 851.6 | 1415.1 | 466.8 | - | - | 144.3 | 45.6 | 0.971 | 37.1 | 0.797 | no depth | no depth | 85 | 4199 |
| centre | full | 4 | inset alone | 0 | - | 2045.7 | 1 | - | - | - | 1335.3 | 592.4 | 164.9 | - | - | 41.6 | 0.929 | 0.3 | 94.7 | 27 | 20490 |
| centre | full | 4 | inset composited | 0 | - | 2045.7 | 1 | - | - | - | 1335.3 | 592.4 | 164.9 | 48.0 | 0.984 | 40.9 | 0.921 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 61.6 | 0.999 | 51.9 | 0.991 | 0.0 | 0.0 | 0 | 4149 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 444.4 | 444.4 | 33.1 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | no depth | no depth | 100 | 0 |
| centre | crop | 3 | blocks + crop | 0-1 | 9 | 733.8 | 2 | 610.0 | 942.5 | 245.3 | - | - | 68.9 | 56.9 | 0.998 | 47.1 | 0.978 | no depth | no depth | 64 | 1486 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 258.9 | 1 | - | - | - | 156.4 | 54.6 | 36.9 | - | - | 49.4 | 0.985 | 0.2 | 0.5 | 30 | 2912 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 258.9 | 1 | - | - | - | 156.4 | 54.6 | 36.9 | 59.1 | 0.998 | 49.4 | 0.985 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 48.3 | 0.980 | 0.0 | 0.0 | 0 | 13163 |
| off-centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 438.4 | 438.4 | 28.1 | - | - | 51.4 | 44.6 | 0.961 | 40.5 | 0.891 | no depth | no depth | 100 | 0 |
| off-centre | full | 2 | blocks | 0-1 | 16 | 761.2 | 2 | 605.2 | 1053.3 | 360.0 | - | - | 148.1 | 45.5 | 0.970 | 41.0 | 0.910 | no depth | no depth | 83 | 2234 |
| off-centre | full | 4 | inset alone | 0 | - | 1354.6 | 1 | - | - | - | 550.6 | 168.6 | 87.2 | - | - | 44.5 | 0.961 | 0.3 | 74.9 | 29 | 9411 |
| off-centre | full | 4 | inset composited | 0 | - | 1354.6 | 1 | - | - | - | 550.6 | 168.6 | 87.2 | 46.2 | 0.975 | 43.8 | 0.954 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.7 | 0.999 | 53.7 | 0.994 | 0.0 | 0.0 | 0 | 2848 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 468.7 | 468.7 | 31.1 | - | - | 51.4 | 56.0 | 0.997 | 47.2 | 0.976 | no depth | no depth | 100 | 0 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 10 | 758.9 | 2 | 637.1 | 1000.5 | 252.6 | - | - | 71.7 | 58.5 | 0.998 | 49.5 | 0.987 | 0.3 | 0.8 | 46 | 1545 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 233.2 | 1 | - | - | - | 125.7 | 47.3 | 27.9 | - | - | 50.4 | 0.989 | 0.2 | 0.5 | 30 | 1982 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 233.2 | 1 | - | - | - | 125.7 | 47.3 | 27.9 | 59.2 | 0.999 | 50.5 | 0.989 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 47.8 | 0.979 | 44.6 | 0.958 | 0.0 | 0.0 | 0 | 38307 |
| close-up | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 443.8 | 443.8 | 43.8 | - | - | 51.4 | 38.3 | 0.878 | 34.9 | 0.695 | no depth | no depth | 100 | 0 |
| close-up | full | 2 | blocks | 0-2 | 10 | 618.9 | 2 | 606.8 | 907.3 | 161.6 | - | - | 187.1 | 39.3 | 0.891 | 35.4 | 0.710 | no depth | no depth | 91 | 3589 |
| close-up | full | 4 | inset alone | 0 | - | 1703.0 | 1 | - | - | - | 796.0 | 305.7 | 196.4 | - | - | 40.1 | 0.914 | 0.3 | 207.4 | 27 | 27899 |
| close-up | full | 4 | inset composited | 0 | - | 1703.0 | 1 | - | - | - | 796.0 | 305.7 | 196.4 | 39.9 | 0.910 | 39.0 | 0.886 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.1 | 1.000 | 55.4 | 0.996 | 0.0 | 0.0 | 0 | 1908 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 448.8 | 448.8 | 36.4 | - | - | 51.4 | 58.8 | 0.999 | 49.1 | 0.986 | no depth | no depth | 100 | 0 |
| close-up | crop | 3 | blocks + crop | 0-1 | 8 | 725.4 | 2 | 604.9 | 910.8 | 214.6 | - | - | 65.7 | 62.4 | 0.999 | 52.6 | 0.993 | 0.2 | 0.6 | 32 | 1299 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 33.1 | 1 | - | - | - | 36.2 | 25.2 | 21.1 | - | - | 52.6 | 0.993 | 0.1 | 0.4 | 32 | 1293 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 33.1 | 1 | - | - | - | 36.2 | 25.2 | 21.1 | 62.3 | 0.999 | 52.6 | 0.993 | - | - | - | - |

## hcg44: 700 x 700 x 158 (hgc44_3axes.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 64 MiB; threshold 0.0009, ramps to 0.006; OS cache warm (the cube and its pyramid were just written or read); load average 1.3 at the start, 4.1 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 64.7 | 1.000 | 55.6 | 0.997 | 0.0 | 0.0 | 0 | 3354 |
| centre | full | 1 | whole level | 1 | 1 | 38.3 | 1 | 309.1 | 309.1 | 27.3 | - | - | 61.9 | 57.9 | 0.999 | 48.5 | 0.995 | 0.3 | 1.0 | 29 | 2387 |
| centre | full | 2 | blocks | 0-2 | 7 | 99.5 | 1 | 386.6 | 386.6 | 135.0 | - | - | 64.5 | 58.8 | 0.999 | 53.7 | 0.996 | 0.1 | 0.2 | 11 | 2985 |
| centre | full | 4 | inset alone | 0 | - | 214.2 | 1 | - | - | - | 125.2 | 50.6 | 21.3 | - | - | 55.2 | 0.997 | 0.2 | 0.5 | 2 | 3271 |
| centre | full | 4 | inset composited | 0 | - | 214.2 | 1 | - | - | - | 125.2 | 50.6 | 21.3 | 59.2 | 1.000 | 54.9 | 0.997 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 66.6 | 1.000 | 56.9 | 0.998 | 0.0 | 0.0 | 0 | 2503 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 38.3 | 1 | 300.0 | 300.0 | 24.5 | - | - | 59.6 | 59.4 | 1.000 | 49.6 | 0.997 | 0.3 | 1.0 | 24 | 1914 |
| centre | crop | 3 | blocks + crop | 0-2 | 7 | 99.5 | 1 | 384.2 | 384.2 | 122.4 | - | - | 61.6 | 65.8 | 1.000 | 56.0 | 0.997 | 0.1 | 0.2 | 6 | 2358 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 38.8 | 1 | - | - | - | 38.9 | 22.0 | 17.7 | - | - | 56.2 | 0.998 | 0.2 | 0.4 | 2 | 2460 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 38.8 | 1 | - | - | - | 38.9 | 22.0 | 17.7 | 65.9 | 1.000 | 56.2 | 0.998 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.4 | 1.000 | 57.8 | 0.998 | 0.0 | 0.0 | 0 | 2301 |
| off-centre | full | 1 | whole level | 1 | 1 | 38.3 | 1 | 305.0 | 305.0 | 26.2 | - | - | 61.7 | 57.8 | 0.999 | 50.1 | 0.997 | 0.3 | 1.1 | 25 | 1719 |
| off-centre | full | 2 | blocks | 0-2 | 7 | 99.5 | 1 | 386.6 | 386.6 | 132.6 | - | - | 64.5 | 57.6 | 0.999 | 54.9 | 0.998 | 0.1 | 0.4 | 13 | 2003 |
| off-centre | full | 4 | inset alone | 0 | - | 135.0 | 1 | - | - | - | 83.7 | 36.9 | 17.2 | - | - | 56.4 | 0.998 | 0.2 | 0.5 | 2 | 2251 |
| off-centre | full | 4 | inset composited | 0 | - | 135.0 | 1 | - | - | - | 83.7 | 36.9 | 17.2 | 58.0 | 0.999 | 57.0 | 0.998 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 69.3 | 1.000 | 59.9 | 0.999 | 0.0 | 0.0 | 0 | 1255 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 38.3 | 1 | 376.5 | 376.5 | 30.4 | - | - | 56.1 | 61.9 | 1.000 | 52.4 | 0.999 | 0.3 | 1.1 | 18 | 1024 |
| off-centre | crop | 3 | blocks + crop | 0-2 | 5 | 99.8 | 1 | 549.9 | 549.9 | 133.7 | - | - | 56.8 | 67.9 | 1.000 | 58.5 | 0.999 | 0.1 | 0.2 | 11 | 1115 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 34.9 | 1 | - | - | - | 46.7 | 32.2 | 12.8 | - | - | 58.3 | 0.999 | 0.2 | 0.4 | 1 | 1238 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 34.9 | 1 | - | - | - | 46.7 | 32.2 | 12.8 | 68.2 | 1.000 | 58.9 | 0.999 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 55.2 | 0.997 | 0.0 | 0.0 | 0 | 8442 |
| close-up | full | 1 | whole level | 1 | 1 | 38.3 | 1 | 453.9 | 453.9 | 38.7 | - | - | 83.6 | 52.0 | 0.998 | 44.8 | 0.992 | 0.3 | 1.0 | 23 | 6465 |
| close-up | full | 2 | blocks | 0-2 | 7 | 99.5 | 1 | 588.7 | 588.7 | 196.0 | - | - | 91.3 | 51.6 | 0.999 | 55.2 | 0.997 | 0.0 | 0.1 | 1 | 8396 |
| close-up | full | 4 | inset alone | 0 | - | 60.5 | 1 | - | - | - | 104.6 | 79.2 | 32.4 | - | - | 53.7 | 0.996 | 0.2 | 0.5 | 2 | 8301 |
| close-up | full | 4 | inset composited | 0 | - | 60.5 | 1 | - | - | - | 104.6 | 79.2 | 32.4 | 51.6 | 0.999 | 55.3 | 0.997 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 72.1 | 1.000 | 62.3 | 0.999 | 0.0 | 0.0 | 0 | 1637 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 38.3 | 1 | 308.7 | 308.7 | 31.9 | - | - | 54.9 | 61.5 | 1.000 | 51.8 | 0.997 | 0.4 | 1.3 | 40 | 984 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 94.6 | 1 | 356.9 | 356.9 | 92.0 | - | - | 57.1 | 71.8 | 1.000 | 62.1 | 0.999 | 0.0 | 0.1 | 0 | 1635 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 5.1 | 1 | - | - | - | 20.3 | 17.1 | 12.7 | - | - | 61.4 | 0.999 | 0.2 | 0.4 | 2 | 1605 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 5.1 | 1 | - | - | - | 20.3 | 17.1 | 12.7 | 71.3 | 1.000 | 61.5 | 0.999 | - | - | - | - |

## hidisc: 1024 x 1024 x 256 (hidisc_1024x1024x256.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 256 MiB; threshold 0.1, ramps to 1.5; OS cache warm (the cube and its pyramid were just written or read); load average 4.1 at the start, 5.5 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.7 | 0.996 | 44.9 | 0.973 | 0.0 | 0.0 | 0 | 97950 |
| centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 342.3 | 342.3 | 34.1 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 | 8 | 90385 |
| centre | full | 2 | blocks | 0-1 | 7 | 377.8 | 1 | 542.3 | 542.3 | 173.7 | - | - | 279.9 | 51.2 | 0.995 | 42.2 | 0.967 | 0.3 | 1.3 | 6 | 92114 |
| centre | full | 4 | inset alone | 0 | - | 724.8 | 1 | - | - | - | 330.6 | 102.3 | 249.1 | - | - | 44.4 | 0.970 | 0.2 | 0.5 | 0 | 97476 |
| centre | full | 4 | inset composited | 0 | - | 724.8 | 1 | - | - | - | 330.6 | 102.3 | 249.1 | 53.1 | 0.996 | 44.5 | 0.972 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.5 | 0.998 | 45.8 | 0.980 | 0.0 | 0.0 | 0 | 88865 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 339.9 | 339.9 | 30.1 | - | - | 227.0 | 51.4 | 0.997 | 41.7 | 0.971 | 0.3 | 1.1 | 6 | 83171 |
| centre | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 498.0 | 498.0 | 155.0 | - | - | 240.1 | 54.4 | 0.998 | 44.7 | 0.979 | 0.1 | 0.9 | 1 | 87952 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 131.0 | 1 | - | - | - | 96.9 | 40.0 | 221.8 | - | - | 45.0 | 0.976 | 0.2 | 0.5 | 0 | 88432 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 131.0 | 1 | - | - | - | 96.9 | 40.0 | 221.8 | 54.9 | 0.998 | 45.2 | 0.978 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.5 | 0.996 | 48.8 | 0.988 | 0.0 | 0.0 | 0 | 40439 |
| off-centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 358.6 | 358.6 | 33.7 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 | 7 | 37615 |
| off-centre | full | 2 | blocks | 0-1 | 7 | 377.8 | 1 | 549.6 | 549.6 | 179.8 | - | - | 296.1 | 51.0 | 0.995 | 45.7 | 0.985 | 0.7 | 1.4 | 7 | 37657 |
| off-centre | full | 4 | inset alone | 0 | - | 470.7 | 1 | - | - | - | 220.9 | 71.7 | 112.3 | - | - | 47.0 | 0.985 | 0.2 | 0.5 | 0 | 40272 |
| off-centre | full | 4 | inset composited | 0 | - | 470.7 | 1 | - | - | - | 220.9 | 71.7 | 112.3 | 51.7 | 0.995 | 47.9 | 0.988 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.999 | 49.7 | 0.990 | 0.0 | 0.0 | 0 | 29708 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 344.1 | 344.1 | 28.8 | - | - | 131.2 | 55.2 | 0.998 | 46.1 | 0.987 | 0.4 | 1.1 | 8 | 27426 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 4 | 335.9 | 1 | 472.3 | 472.3 | 104.1 | - | - | 135.9 | 58.5 | 0.999 | 49.4 | 0.989 | 0.1 | 0.4 | 1 | 29272 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 118.0 | 1 | - | - | - | 75.4 | 30.5 | 87.3 | - | - | 47.4 | 0.987 | 0.2 | 0.5 | 1 | 29492 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 118.0 | 1 | - | - | - | 75.4 | 30.5 | 87.3 | 58.5 | 0.999 | 49.5 | 0.990 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 50.1 | 0.991 | 45.0 | 0.976 | 0.0 | 0.0 | 0 | 191044 |
| close-up | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 609.9 | 609.9 | 49.1 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 | 2 | 186396 |
| close-up | full | 2 | blocks | 0-1 | 7 | 377.8 | 1 | 896.5 | 896.5 | 228.7 | - | - | 918.8 | 45.9 | 0.984 | 39.8 | 0.959 | 0.3 | 1.0 | 2 | 187085 |
| close-up | full | 4 | inset alone | 0 | - | 221.5 | 1 | - | - | - | 181.8 | 85.5 | 409.1 | - | - | 43.3 | 0.969 | 0.2 | 0.5 | 0 | 190748 |
| close-up | full | 4 | inset composited | 0 | - | 221.5 | 1 | - | - | - | 181.8 | 85.5 | 409.1 | 47.2 | 0.986 | 43.7 | 0.971 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.5 | 0.999 | 47.9 | 0.988 | 0.0 | 0.0 | 0 | 90562 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 516.3 | 516.3 | 42.5 | - | - | 240.8 | 50.2 | 0.997 | 40.6 | 0.977 | 0.3 | 0.9 | 2 | 88677 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 733.9 | 733.9 | 148.7 | - | - | 244.0 | 53.5 | 0.998 | 43.9 | 0.984 | 0.1 | 0.9 | 1 | 90069 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 17.1 | 1 | - | - | - | 53.1 | 43.1 | 204.6 | - | - | 46.0 | 0.985 | 0.1 | 0.4 | 0 | 90313 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 17.1 | 1 | - | - | - | 53.1 | 43.1 | 204.6 | 55.8 | 0.998 | 46.2 | 0.986 | - | - | - | - |

## hidisc-b16: 1024 x 1024 x 256 (hidisc_1024x1024x256.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 256 MiB; threshold 0.1, ramps to 1.5; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read); load average 4.9 at the start, 3.8 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.7 | 0.996 | 44.9 | 0.973 | 0.0 | 0.0 | 0 | 97950 |
| centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 379.5 | 379.5 | 33.5 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 | 8 | 90385 |
| centre | full | 2 | blocks | 0-1 | 10 | 378.3 | 1 | 591.9 | 591.9 | 203.4 | - | - | 281.0 | 51.7 | 0.995 | 42.9 | 0.968 | 0.1 | 1.1 | 5 | 93184 |
| centre | full | 4 | inset alone | 0 | - | 724.8 | 1 | - | - | - | 323.7 | 105.2 | 249.1 | - | - | 44.4 | 0.970 | 0.2 | 0.5 | 0 | 97476 |
| centre | full | 4 | inset composited | 0 | - | 724.8 | 1 | - | - | - | 323.7 | 105.2 | 249.1 | 53.0 | 0.996 | 44.6 | 0.972 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.5 | 0.998 | 45.8 | 0.980 | 0.0 | 0.0 | 0 | 88865 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 399.9 | 399.9 | 31.6 | - | - | 227.0 | 51.4 | 0.997 | 41.7 | 0.971 | 0.3 | 1.1 | 6 | 83171 |
| centre | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 564.6 | 564.6 | 157.8 | - | - | 240.1 | 54.4 | 0.998 | 44.7 | 0.979 | 0.1 | 0.9 | 1 | 87952 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 131.0 | 1 | - | - | - | 102.8 | 43.2 | 221.8 | - | - | 45.0 | 0.976 | 0.2 | 0.5 | 0 | 88432 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 131.0 | 1 | - | - | - | 102.8 | 43.2 | 221.8 | 54.9 | 0.998 | 45.2 | 0.978 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.5 | 0.996 | 48.8 | 0.988 | 0.0 | 0.0 | 0 | 40439 |
| off-centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 349.9 | 349.9 | 25.1 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 | 7 | 37615 |
| off-centre | full | 2 | blocks | 0-1 | 10 | 378.3 | 1 | 577.2 | 577.2 | 203.7 | - | - | 296.8 | 51.6 | 0.995 | 47.0 | 0.986 | 0.2 | 1.3 | 5 | 38538 |
| off-centre | full | 4 | inset alone | 0 | - | 470.7 | 1 | - | - | - | 224.1 | 66.7 | 112.3 | - | - | 47.0 | 0.985 | 0.2 | 0.5 | 0 | 40272 |
| off-centre | full | 4 | inset composited | 0 | - | 470.7 | 1 | - | - | - | 224.1 | 66.7 | 112.3 | 52.0 | 0.995 | 48.5 | 0.988 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.999 | 49.7 | 0.990 | 0.0 | 0.0 | 0 | 29708 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 333.2 | 333.2 | 28.6 | - | - | 131.2 | 55.2 | 0.998 | 46.1 | 0.987 | 0.4 | 1.1 | 8 | 27426 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 4 | 335.9 | 1 | 471.7 | 471.7 | 106.1 | - | - | 135.9 | 58.5 | 0.999 | 49.4 | 0.989 | 0.1 | 0.4 | 1 | 29272 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 118.0 | 1 | - | - | - | 78.0 | 33.6 | 87.3 | - | - | 47.4 | 0.987 | 0.2 | 0.5 | 1 | 29492 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 118.0 | 1 | - | - | - | 78.0 | 33.6 | 87.3 | 58.5 | 0.999 | 49.5 | 0.990 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 50.1 | 0.991 | 45.0 | 0.976 | 0.0 | 0.0 | 0 | 191044 |
| close-up | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 356.7 | 356.7 | 46.6 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 | 2 | 186396 |
| close-up | full | 2 | blocks | 0-1 | 10 | 378.3 | 1 | 619.3 | 619.3 | 260.8 | - | - | 927.3 | 46.8 | 0.986 | 41.1 | 0.964 | 0.1 | 0.9 | 2 | 187991 |
| close-up | full | 4 | inset alone | 0 | - | 221.5 | 1 | - | - | - | 151.2 | 75.0 | 409.1 | - | - | 43.3 | 0.969 | 0.2 | 0.5 | 0 | 190748 |
| close-up | full | 4 | inset composited | 0 | - | 221.5 | 1 | - | - | - | 151.2 | 75.0 | 409.1 | 47.7 | 0.986 | 44.1 | 0.972 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.5 | 0.999 | 47.9 | 0.988 | 0.0 | 0.0 | 0 | 90562 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 342.1 | 342.1 | 35.1 | - | - | 240.8 | 50.2 | 0.997 | 40.6 | 0.977 | 0.3 | 0.9 | 2 | 88677 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 492.8 | 492.8 | 114.8 | - | - | 244.0 | 53.5 | 0.998 | 43.9 | 0.984 | 0.1 | 0.9 | 1 | 90069 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 17.1 | 1 | - | - | - | 28.0 | 22.9 | 204.6 | - | - | 46.0 | 0.985 | 0.1 | 0.4 | 0 | 90313 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 17.1 | 1 | - | - | - | 28.0 | 22.9 | 204.6 | 55.8 | 0.998 | 46.2 | 0.986 | - | - | - | - |

## large: 2000 x 2000 x 520 (large_2000x2000x520.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 5, ramps to 15; OS cache warm (the cube and its pyramid were just written or read); load average 4.2 at the start, 4.7 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.7 | 0.999 | 50.0 | 0.995 | 0.0 | 0.0 | 0 | 24623 |
| centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 958.3 | 958.3 | 32.2 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 935.4 | 935.4 | 64.9 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 4 | inset alone | 1 | - | 709.2 | 1 | - | - | - | 356.7 | 97.5 | 61.4 | - | - | 39.6 | 0.970 | 0.5 | 2.4 | 12 | 21690 |
| centre | full | 4 | inset composited | 1 | - | 709.2 | 1 | - | - | - | 356.7 | 97.5 | 61.4 | 46.6 | 0.995 | 39.9 | 0.971 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 60.2 | 1.000 | 50.8 | 0.996 | 0.0 | 0.0 | 0 | 19697 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 928.6 | 928.6 | 26.6 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 859.6 | 859.6 | 63.4 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 1003.5 | 1 | - | - | - | 418.1 | 91.9 | 59.5 | - | - | 47.6 | 0.993 | 0.2 | 0.6 | 1 | 19590 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 1003.5 | 1 | - | - | - | 418.1 | 91.9 | 59.5 | 56.7 | 0.999 | 47.8 | 0.993 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.9 | 0.999 | 59.1 | 0.999 | 0.0 | 0.0 | 0 | 3069 |
| off-centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 919.4 | 919.4 | 37.9 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 881.8 | 881.8 | 64.1 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 4 | inset alone | 0 | - | 3496.7 | 1 | - | - | - | 1450.5 | 188.1 | 17.0 | - | - | 57.3 | 0.999 | 0.3 | 0.9 | 2 | 3003 |
| off-centre | full | 4 | inset composited | 0 | - | 3496.7 | 1 | - | - | - | 1450.5 | 188.1 | 17.0 | 45.7 | 0.994 | 55.8 | 0.999 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 68.0 | 1.000 | 59.8 | 0.999 | 0.0 | 0.0 | 0 | 2206 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 910.6 | 910.6 | 23.1 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 855.1 | 855.1 | 55.0 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 903.3 | 1 | - | - | - | 363.7 | 69.6 | 14.7 | - | - | 57.9 | 0.999 | 0.3 | 0.9 | 2 | 2168 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 903.3 | 1 | - | - | - | 363.7 | 69.6 | 14.7 | 63.6 | 1.000 | 57.0 | 0.999 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 51.6 | 0.997 | 51.5 | 0.996 | 0.0 | 0.0 | 0 | 20100 |
| close-up | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 924.0 | 924.0 | 39.7 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.7 | 3.7 | 21 | 15942 |
| close-up | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 898.3 | 898.3 | 91.4 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.7 | 3.7 | 21 | 15942 |
| close-up | full | 4 | inset alone | 0 | - | 1634.9 | 1 | - | - | - | 665.6 | 167.5 | 60.7 | - | - | 50.2 | 0.995 | 0.2 | 0.5 | 1 | 19835 |
| close-up | full | 4 | inset composited | 0 | - | 1634.9 | 1 | - | - | - | 665.6 | 167.5 | 60.7 | 41.0 | 0.976 | 47.8 | 0.991 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.4 | 1.000 | 53.7 | 0.998 | 0.0 | 0.0 | 0 | 10907 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 1178.7 | 1178.7 | 33.8 | - | - | 79.3 | 52.1 | 0.998 | 43.1 | 0.986 | 0.6 | 4.2 | 21 | 8577 |
| close-up | crop | 3 | blocks + crop | 0-1 | 8 | 1527.5 | 2 | 1139.7 | 1514.3 | 298.7 | - | - | 82.4 | 53.5 | 0.999 | 43.9 | 0.988 | 0.7 | 4.2 | 18 | 8972 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 126.9 | 1 | - | - | - | 77.2 | 34.0 | 38.0 | - | - | 52.7 | 0.997 | 0.2 | 0.6 | 1 | 10752 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 126.9 | 1 | - | - | - | 77.2 | 34.0 | 38.0 | 61.6 | 1.000 | 52.8 | 0.997 | - | - | - | - |

## large-b32: 2000 x 2000 x 520 (large_2000x2000x520.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 5, ramps to 15; VISIVO_XR_MAX_BLOCKS=32; OS cache warm (the cube and its pyramid were just written or read); load average 12.6 at the start, 6.1 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.7 | 0.999 | 50.0 | 0.995 | 0.0 | 0.0 | 0 | 24623 |
| centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 2882.5 | 2882.5 | 45.9 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 1495.1 | 1495.1 | 91.2 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 4 | inset alone | 1 | - | 709.2 | 1 | - | - | - | 713.3 | 119.4 | 61.4 | - | - | 39.6 | 0.970 | 0.5 | 2.4 | 12 | 21690 |
| centre | full | 4 | inset composited | 1 | - | 709.2 | 1 | - | - | - | 713.3 | 119.4 | 61.4 | 46.6 | 0.995 | 39.9 | 0.971 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 60.2 | 1.000 | 50.8 | 0.996 | 0.0 | 0.0 | 0 | 19697 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 941.2 | 941.2 | 31.2 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 925.4 | 925.4 | 61.2 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 1003.5 | 1 | - | - | - | 725.6 | 94.2 | 59.5 | - | - | 47.6 | 0.993 | 0.2 | 0.6 | 1 | 19590 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 1003.5 | 1 | - | - | - | 725.6 | 94.2 | 59.5 | 56.7 | 0.999 | 47.8 | 0.993 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.9 | 0.999 | 59.1 | 0.999 | 0.0 | 0.0 | 0 | 3069 |
| off-centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 946.5 | 946.5 | 60.1 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 886.1 | 886.1 | 530.8 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 4 | inset alone | 0 | - | 3496.7 | 1 | - | - | - | 1495.5 | 197.8 | 17.0 | - | - | 57.3 | 0.999 | 0.3 | 0.9 | 2 | 3003 |
| off-centre | full | 4 | inset composited | 0 | - | 3496.7 | 1 | - | - | - | 1495.5 | 197.8 | 17.0 | 45.7 | 0.994 | 55.8 | 0.999 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 68.0 | 1.000 | 59.8 | 0.999 | 0.0 | 0.0 | 0 | 2206 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 911.8 | 911.8 | 45.8 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 896.8 | 896.8 | 402.1 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 903.3 | 1 | - | - | - | 368.5 | 70.5 | 14.7 | - | - | 57.9 | 0.999 | 0.3 | 0.9 | 2 | 2168 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 903.3 | 1 | - | - | - | 368.5 | 70.5 | 14.7 | 63.6 | 1.000 | 57.0 | 0.999 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 51.6 | 0.997 | 51.5 | 0.996 | 0.0 | 0.0 | 0 | 20100 |
| close-up | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 938.5 | 938.5 | 45.0 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.7 | 3.7 | 21 | 15942 |
| close-up | full | 2 | blocks | 0-2 | 32 | 2263.2 | 3 | 1099.3 | 2300.1 | 800.6 | - | - | 371.6 | 42.0 | 0.984 | 42.2 | 0.980 | 0.7 | 3.7 | 16 | 16843 |
| close-up | full | 4 | inset alone | 0 | - | 1634.9 | 1 | - | - | - | 647.1 | 167.8 | 60.7 | - | - | 50.2 | 0.995 | 0.2 | 0.5 | 1 | 19835 |
| close-up | full | 4 | inset composited | 0 | - | 1634.9 | 1 | - | - | - | 647.1 | 167.8 | 60.7 | 42.4 | 0.986 | 50.7 | 0.995 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.4 | 1.000 | 53.7 | 0.998 | 0.0 | 0.0 | 0 | 10907 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 912.8 | 912.8 | 33.1 | - | - | 79.3 | 52.1 | 0.998 | 43.1 | 0.986 | 0.6 | 4.2 | 21 | 8577 |
| close-up | crop | 3 | blocks + crop | 0 | 18 | 2182.7 | 3 | 1080.4 | 1985.6 | 567.3 | - | - | 88.0 | 61.5 | 1.000 | 52.8 | 0.997 | 0.4 | 1.0 | 1 | 10757 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 126.9 | 1 | - | - | - | 72.4 | 30.6 | 38.0 | - | - | 52.7 | 0.997 | 0.2 | 0.6 | 1 | 10752 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 126.9 | 1 | - | - | - | 72.4 | 30.6 | 38.0 | 61.6 | 1.000 | 52.9 | 0.997 | - | - | - | - |

## multiscale: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; OS cache warm (the cube and its pyramid were just written or read); load average 8.3 at the start, 4.2 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 | 0 | 176539 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 652.6 | 652.6 | 63.7 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 599.3 | 599.3 | 128.2 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 217.1 | 82.2 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 37.3 | 9 | 160311 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 217.1 | 82.2 | 322.1 | 37.1 | 0.957 | 35.2 | 0.930 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 | 0 | 39403 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 576.7 | 576.7 | 40.1 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 | 12 | 34587 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 837.9 | 837.9 | 206.9 | - | - | 204.2 | 54.9 | 0.996 | 45.7 | 0.970 | 0.2 | 0.8 | 1 | 39118 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 287.5 | 113.9 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 | 1 | 39103 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 287.5 | 113.9 | 130.2 | 54.9 | 0.997 | 45.8 | 0.972 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 | 0 | 73250 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 591.0 | 591.0 | 55.5 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 585.4 | 585.4 | 115.6 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 924.1 | 257.8 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 | 1 | 72636 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 924.1 | 257.8 | 210.5 | 38.9 | 0.970 | 42.8 | 0.962 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 | 0 | 20387 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 574.8 | 574.8 | 36.4 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.6 | 9 | 18623 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 846.8 | 846.8 | 193.4 | - | - | 140.9 | 56.3 | 0.997 | 47.3 | 0.978 | 0.3 | 1.0 | 1 | 20245 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 230.5 | 87.5 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 | 1 | 20237 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 230.5 | 87.5 | 82.2 | 56.1 | 0.997 | 47.0 | 0.978 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 | 0 | 66536 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 603.9 | 603.9 | 69.1 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 588.0 | 588.0 | 131.3 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 809.9 | 247.4 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 2.8 | 4 | 64071 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 809.9 | 247.4 | 181.0 | 34.6 | 0.922 | 43.6 | 0.968 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 | 0 | 8093 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 587.4 | 587.4 | 43.4 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.8 | 8 | 7478 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 829.9 | 829.9 | 167.7 | - | - | 83.0 | 61.8 | 0.999 | 52.4 | 0.993 | 0.3 | 0.7 | 1 | 8031 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 66.0 | 42.7 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 | 1 | 8039 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 66.0 | 42.7 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - | - | - |

## multiscale-b16: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read); load average 3.8 at the start, 8.7 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 | 0 | 176539 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 654.5 | 654.5 | 60.9 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 2 | blocks | 0-1 | 15 | 1500.7 | 2 | 737.7 | 1504.4 | 425.0 | - | - | 1584.2 | 39.7 | 0.968 | 39.5 | 0.952 | 0.3 | 2.1 | 3 | 170777 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 215.8 | 75.0 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 37.3 | 9 | 160311 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 215.8 | 75.0 | 322.1 | 39.1 | 0.966 | 36.0 | 0.936 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 | 0 | 39403 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 582.5 | 582.5 | 43.9 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 | 12 | 34587 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 849.8 | 849.8 | 201.9 | - | - | 204.2 | 54.9 | 0.996 | 45.7 | 0.970 | 0.2 | 0.8 | 1 | 39118 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 275.7 | 109.5 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 | 1 | 39103 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 275.7 | 109.5 | 130.2 | 54.9 | 0.997 | 45.8 | 0.972 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 | 0 | 73250 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 609.6 | 609.6 | 59.8 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 2 | blocks | 0-1 | 15 | 1500.7 | 2 | 742.1 | 1489.3 | 503.4 | - | - | 1175.9 | 39.5 | 0.972 | 36.8 | 0.940 | 2.2 | 26.6 | 14 | 62886 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 937.5 | 261.6 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 | 1 | 72636 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 937.5 | 261.6 | 210.5 | 40.3 | 0.974 | 42.9 | 0.963 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 | 0 | 20387 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 766.6 | 766.6 | 34.0 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.6 | 9 | 18623 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 923.8 | 1353.9 | 223.3 | - | - | 140.9 | 56.3 | 0.997 | 47.3 | 0.978 | 0.3 | 1.0 | 1 | 20245 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 331.9 | 132.4 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 | 1 | 20237 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 331.9 | 132.4 | 82.2 | 56.1 | 0.997 | 47.0 | 0.978 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 | 0 | 66536 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 816.5 | 816.5 | 78.5 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 2 | blocks | 0-1 | 15 | 1500.7 | 3 | 999.7 | 2028.6 | 273.8 | - | - | 1581.0 | 35.6 | 0.935 | 39.6 | 0.959 | 0.4 | 6.1 | 15 | 56392 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 1108.9 | 438.3 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 2.8 | 4 | 64071 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 1108.9 | 438.3 | 181.0 | 35.8 | 0.936 | 43.8 | 0.969 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 | 0 | 8093 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 822.3 | 822.3 | 41.7 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.8 | 8 | 7478 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 951.5 | 1400.6 | 219.3 | - | - | 83.0 | 61.8 | 0.999 | 52.4 | 0.993 | 0.3 | 0.7 | 1 | 8031 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 95.5 | 67.2 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 | 1 | 8039 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 95.5 | 67.2 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - | - | - |

## multiscale-eye1680: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; OS cache warm (the cube and its pyramid were just written or read); load average 6.4 at the start, 12.6 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 49.4 | 0.988 | 45.8 | 0.975 | 0.0 | 0.0 | 0 | 474944 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 678.9 | 678.9 | 133.9 | - | - | 3699.8 | 37.0 | 0.959 | 35.1 | 0.930 | 1.1 | 38.2 | 9 | 431056 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 676.5 | 676.5 | 259.3 | - | - | 3699.8 | 37.0 | 0.959 | 35.1 | 0.930 | 1.1 | 38.2 | 9 | 431056 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 318.4 | 168.6 | 800.6 | - | - | 35.0 | 0.928 | 0.5 | 37.3 | 9 | 431223 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 318.4 | 168.6 | 800.6 | 37.0 | 0.959 | 35.1 | 0.931 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.2 | 0.998 | 48.1 | 0.983 | 0.0 | 0.0 | 0 | 106082 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 693.9 | 693.9 | 82.4 | - | - | 423.4 | 49.5 | 0.996 | 41.0 | 0.973 | 0.6 | 5.2 | 12 | 92977 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 842.9 | 1298.8 | 404.6 | - | - | 475.2 | 56.9 | 0.998 | 47.8 | 0.983 | 0.3 | 0.8 | 1 | 105148 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 425.1 | 255.9 | 293.7 | - | - | 47.1 | 0.982 | 0.2 | 0.6 | 1 | 105207 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 425.1 | 255.9 | 293.7 | 56.7 | 0.998 | 47.6 | 0.983 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 49.9 | 0.989 | 46.3 | 0.975 | 0.0 | 0.0 | 0 | 197416 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 676.2 | 676.2 | 104.7 | - | - | 2752.8 | 38.3 | 0.971 | 36.8 | 0.948 | 2.2 | 26.8 | 14 | 169243 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 691.3 | 691.3 | 213.7 | - | - | 2752.8 | 38.3 | 0.971 | 36.8 | 0.948 | 2.2 | 26.8 | 14 | 169243 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 1246.4 | 521.5 | 491.9 | - | - | 45.1 | 0.973 | 0.3 | 5.1 | 1 | 195728 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 1246.4 | 521.5 | 491.9 | 38.9 | 0.973 | 43.7 | 0.973 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.998 | 49.6 | 0.987 | 0.0 | 0.0 | 0 | 54985 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 946.9 | 946.9 | 98.3 | - | - | 296.8 | 52.5 | 0.998 | 43.7 | 0.983 | 0.7 | 6.8 | 9 | 50248 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 1145.1 | 1889.7 | 261.2 | - | - | 322.0 | 58.5 | 0.998 | 49.4 | 0.987 | 0.3 | 0.9 | 1 | 54621 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 576.5 | 367.2 | 178.1 | - | - | 48.3 | 0.986 | 0.2 | 0.8 | 1 | 54674 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 576.5 | 367.2 | 178.1 | 57.9 | 0.998 | 48.8 | 0.987 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.7 | 0.986 | 47.6 | 0.982 | 0.0 | 0.0 | 0 | 179251 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 1056.7 | 1056.7 | 187.2 | - | - | 3365.1 | 34.5 | 0.925 | 39.5 | 0.964 | 0.6 | 196.9 | 24 | 136960 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 1072.0 | 1072.0 | 182.3 | - | - | 3365.1 | 34.5 | 0.925 | 39.5 | 0.964 | 0.6 | 196.9 | 24 | 136960 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 1998.2 | 1205.1 | 415.9 | - | - | 46.6 | 0.980 | 0.3 | 2.9 | 4 | 172542 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 1998.2 | 1205.1 | 415.9 | 34.6 | 0.927 | 44.7 | 0.979 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.0 | 1.000 | 55.5 | 0.997 | 0.0 | 0.0 | 0 | 21876 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 941.8 | 941.8 | 114.3 | - | - | 197.4 | 54.8 | 0.999 | 45.4 | 0.995 | 0.4 | 2.9 | 7 | 20244 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 1120.7 | 1779.8 | 254.0 | - | - | 201.7 | 64.6 | 1.000 | 55.1 | 0.997 | 0.3 | 0.7 | 1 | 21686 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 217.2 | 194.7 | 78.1 | - | - | 54.7 | 0.996 | 0.2 | 0.4 | 1 | 21706 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 217.2 | 194.7 | 78.1 | 64.5 | 1.000 | 55.0 | 0.997 | - | - | - | - |

## multiscale-n128b24: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; VISIVO_RENDER_OOC_NODE=128 VISIVO_XR_MAX_BLOCKS=24; OS cache warm (the cube and its pyramid were just written or read); load average 8.7 at the start, 6.4 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 | 0 | 176539 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 793.8 | 793.8 | 80.6 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 797.2 | 797.2 | 159.5 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 321.5 | 127.4 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 37.3 | 9 | 160311 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 321.5 | 127.4 | 322.1 | 37.1 | 0.957 | 35.2 | 0.930 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 | 0 | 39403 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 780.0 | 780.0 | 45.4 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 | 12 | 34587 |
| centre | crop | 3 | blocks + crop | 0-1 | 22 | 702.4 | 1 | 1072.6 | 1072.6 | 545.1 | - | - | 198.5 | 52.1 | 0.996 | 42.9 | 0.969 | 0.4 | 2.4 | 4 | 37884 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 416.5 | 214.6 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 | 1 | 39103 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 416.5 | 214.6 | 130.2 | 54.3 | 0.996 | 45.4 | 0.971 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 | 0 | 73250 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 783.0 | 783.0 | 72.7 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 795.9 | 795.9 | 142.0 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 1268.1 | 447.3 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 | 1 | 72636 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 1268.1 | 447.3 | 210.5 | 38.9 | 0.970 | 42.8 | 0.962 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 | 0 | 20387 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 642.3 | 642.3 | 37.0 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.6 | 9 | 18623 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 22 | 702.4 | 1 | 851.5 | 851.5 | 397.4 | - | - | 136.0 | 53.0 | 0.997 | 43.9 | 0.976 | 0.6 | 7.0 | 6 | 19134 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 252.3 | 93.8 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 | 1 | 20237 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 252.3 | 93.8 | 82.2 | 55.2 | 0.997 | 46.7 | 0.978 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 | 0 | 66536 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 609.9 | 609.9 | 71.7 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 600.4 | 600.4 | 140.4 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 814.2 | 255.0 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 2.8 | 4 | 64071 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 814.2 | 255.0 | 181.0 | 34.6 | 0.922 | 43.6 | 0.968 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 | 0 | 8093 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 581.5 | 581.5 | 40.0 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.8 | 8 | 7478 |
| close-up | crop | 3 | blocks + crop | 0-1 | 24 | 719.2 | 1 | 786.7 | 786.7 | 387.3 | - | - | 82.7 | 60.0 | 0.999 | 50.5 | 0.993 | 0.2 | 1.1 | 1 | 7980 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 66.6 | 44.4 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 | 1 | 8039 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 66.6 | 44.4 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - | - | - |

