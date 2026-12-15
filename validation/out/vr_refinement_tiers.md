# VR refinement tiers against a level-0 reference (epic #897)

Frames drawn by the backend's render session for fixed headset poses (eye buffer 1024 px, 90 degree field of view, quality 95; reference JPEG 100 at level 0, same pose, look and crop). PSNR (dB) and SSIM are the mean of the two eyes. *frame*: the whole eye buffer; *rect*: the inset's rectangle (36 degrees around the view axis). Depth error in level-0 voxels where both frames have a sample, both eyes pooled; *depth missing*: the share of the reference's samples the frame lacks; *depth n*: samples compared; "no depth" where fewer than 200 samples were compared or more than 50% are missing. Each pose is measured in fresh whole-level and block sessions (nothing cached by the session; the OS file cache is warm). *first ms*: pose to the first frame; *settled ms*: until the frame stopped saying *refining* (the page asks the same pose again); *revisit ms*: the same pose again after another one, the session's block cache warm; *inset ms*: the inset frame, first (region read) and again (region kept). The page waits 600 ms of stillness before it asks for the inset. The load average in each section says how busy the machine was: the base runs were repeated on an otherwise idle machine (load 1.5 to 2.4) for the timings; the variant runs were taken while other work ran.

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

Apple M5 Max, 18 cores, 64 GiB; GPU budget 512 MiB; threshold 0.0065, ramps to 0.014; OS cache warm (the cube and its pyramid were just written or read); load average 1.8 at the start, 1.5 at the end.

The whole-level frame has a first hit in under 0.01 % of its pixels (the depth is valid, `depth_unavailable` is null; there is nothing to hit), so it has no depth: centre full; centre crop; off-centre full; off-centre crop; close-up full; close-up crop.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 45.4 | 0.962 | 0.0 | 0.0 | 0 | 28029 |
| centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 468.8 | 468.8 | 40.8 | - | - | 51.5 | 44.6 | 0.962 | 36.6 | 0.756 | no depth | no depth | 100 | 1 |
| centre | full | 2 | blocks | 0-2 | 8 | 517.4 | 1 | 633.1 | 633.1 | 177.3 | - | - | 124.1 | 45.4 | 0.970 | 37.1 | 0.796 | no depth | no depth | 85 | 4092 |
| centre | full | 4 | inset alone | 0 | - | 2045.7 | 1 | - | - | - | 894.1 | 310.7 | 164.9 | - | - | 41.6 | 0.929 | 0.3 | 94.7 | 27 | 20490 |
| centre | full | 4 | inset composited | 0 | - | 2045.7 | 1 | - | - | - | 894.1 | 310.7 | 164.9 | 47.7 | 0.983 | 40.9 | 0.921 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 61.6 | 0.999 | 51.9 | 0.991 | 0.0 | 0.0 | 0 | 4149 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 434.4 | 434.4 | 24.0 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | no depth | no depth | 100 | 0 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 258.5 | 1 | 429.5 | 429.5 | 56.0 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | no depth | no depth | 100 | 0 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 258.9 | 1 | - | - | - | 138.6 | 52.2 | 36.9 | - | - | 49.4 | 0.985 | 0.2 | 0.5 | 30 | 2912 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 258.9 | 1 | - | - | - | 138.6 | 52.2 | 36.9 | 58.9 | 0.998 | 49.2 | 0.985 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 48.3 | 0.980 | 0.0 | 0.0 | 0 | 13163 |
| off-centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 425.1 | 425.1 | 36.8 | - | - | 51.4 | 44.6 | 0.961 | 40.5 | 0.891 | no depth | no depth | 100 | 0 |
| off-centre | full | 2 | blocks | 0-2 | 8 | 517.4 | 1 | 678.5 | 678.5 | 171.8 | - | - | 126.1 | 45.3 | 0.969 | 41.0 | 0.910 | no depth | no depth | 83 | 2234 |
| off-centre | full | 4 | inset alone | 0 | - | 1354.6 | 1 | - | - | - | 553.7 | 152.8 | 87.2 | - | - | 44.5 | 0.961 | 0.3 | 74.9 | 29 | 9411 |
| off-centre | full | 4 | inset composited | 0 | - | 1354.6 | 1 | - | - | - | 553.7 | 152.8 | 87.2 | 46.0 | 0.973 | 43.8 | 0.954 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.7 | 0.999 | 53.7 | 0.994 | 0.0 | 0.0 | 0 | 2848 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 416.3 | 416.3 | 30.2 | - | - | 51.4 | 56.0 | 0.997 | 47.2 | 0.976 | no depth | no depth | 100 | 0 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 7 | 625.1 | 1 | 692.2 | 692.2 | 186.1 | - | - | 62.8 | 57.3 | 0.998 | 48.2 | 0.983 | no depth | no depth | 73 | 780 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 233.2 | 1 | - | - | - | 128.0 | 46.1 | 27.9 | - | - | 50.4 | 0.989 | 0.2 | 0.5 | 30 | 1982 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 233.2 | 1 | - | - | - | 128.0 | 46.1 | 27.9 | 59.2 | 0.999 | 50.5 | 0.989 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 47.8 | 0.979 | 44.6 | 0.958 | 0.0 | 0.0 | 0 | 38307 |
| close-up | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 430.3 | 430.3 | 41.7 | - | - | 51.4 | 38.3 | 0.878 | 34.9 | 0.695 | no depth | no depth | 100 | 0 |
| close-up | full | 2 | blocks | 0-2 | 8 | 517.4 | 1 | 675.6 | 675.6 | 216.4 | - | - | 187.1 | 39.3 | 0.891 | 35.4 | 0.710 | no depth | no depth | 91 | 3589 |
| close-up | full | 4 | inset alone | 0 | - | 1703.0 | 1 | - | - | - | 777.6 | 286.3 | 196.4 | - | - | 40.1 | 0.914 | 0.3 | 207.4 | 27 | 27899 |
| close-up | full | 4 | inset composited | 0 | - | 1703.0 | 1 | - | - | - | 777.6 | 286.3 | 196.4 | 39.9 | 0.910 | 39.0 | 0.886 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.1 | 1.000 | 55.4 | 0.996 | 0.0 | 0.0 | 0 | 1908 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 427.4 | 427.4 | 31.7 | - | - | 51.4 | 58.8 | 0.999 | 49.1 | 0.986 | no depth | no depth | 100 | 0 |
| close-up | crop | 3 | blocks + crop | 0-1 | 8 | 725.4 | 2 | 600.1 | 909.6 | 217.3 | - | - | 65.7 | 62.4 | 0.999 | 52.6 | 0.993 | 0.2 | 0.6 | 32 | 1299 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 33.1 | 1 | - | - | - | 38.7 | 24.1 | 21.1 | - | - | 52.6 | 0.993 | 0.1 | 0.4 | 32 | 1293 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 33.1 | 1 | - | - | - | 38.7 | 24.1 | 21.1 | 62.3 | 0.999 | 52.6 | 0.993 | - | - | - | - |

## apertif-b16: 661 x 661 x 1218 (3D_Ape-DR1_200426041_AP_B021_HI_image_cube0.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 512 MiB; threshold 0.0065, ramps to 0.014; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read); load average 3.3 at the start, 4.4 at the end.

The whole-level frame has a first hit in under 0.01 % of its pixels (the depth is valid, `depth_unavailable` is null; there is nothing to hit), so it has no depth: centre full; centre crop; off-centre full; off-centre crop; close-up full; close-up crop.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 45.4 | 0.962 | 0.0 | 0.0 | 0 | 28029 |
| centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 468.0 | 468.0 | 40.7 | - | - | 51.5 | 44.6 | 0.962 | 36.6 | 0.756 | no depth | no depth | 100 | 1 |
| centre | full | 2 | blocks | 0-1 | 16 | 761.2 | 2 | 598.1 | 1052.4 | 338.0 | - | - | 144.3 | 45.6 | 0.971 | 37.1 | 0.797 | no depth | no depth | 85 | 4199 |
| centre | full | 4 | inset alone | 0 | - | 2045.7 | 1 | - | - | - | 910.2 | 336.2 | 164.9 | - | - | 41.6 | 0.929 | 0.3 | 94.7 | 27 | 20490 |
| centre | full | 4 | inset composited | 0 | - | 2045.7 | 1 | - | - | - | 910.2 | 336.2 | 164.9 | 48.0 | 0.984 | 40.9 | 0.921 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 61.6 | 0.999 | 51.9 | 0.991 | 0.0 | 0.0 | 0 | 4149 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 429.4 | 429.4 | 31.4 | - | - | 51.4 | 55.4 | 0.996 | 45.6 | 0.967 | no depth | no depth | 100 | 0 |
| centre | crop | 3 | blocks + crop | 0-1 | 9 | 733.8 | 2 | 624.3 | 927.5 | 250.1 | - | - | 68.9 | 56.9 | 0.998 | 47.1 | 0.978 | no depth | no depth | 64 | 1486 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 258.9 | 1 | - | - | - | 152.4 | 53.6 | 36.9 | - | - | 49.4 | 0.985 | 0.2 | 0.5 | 30 | 2912 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 258.9 | 1 | - | - | - | 152.4 | 53.6 | 36.9 | 59.1 | 0.998 | 49.4 | 0.985 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 52.7 | 0.993 | 48.3 | 0.980 | 0.0 | 0.0 | 0 | 13163 |
| off-centre | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 434.9 | 434.9 | 35.6 | - | - | 51.4 | 44.6 | 0.961 | 40.5 | 0.891 | no depth | no depth | 100 | 0 |
| off-centre | full | 2 | blocks | 0-1 | 16 | 761.2 | 2 | 578.7 | 1014.4 | 361.5 | - | - | 148.1 | 45.5 | 0.970 | 41.0 | 0.910 | no depth | no depth | 83 | 2234 |
| off-centre | full | 4 | inset alone | 0 | - | 1354.6 | 1 | - | - | - | 519.7 | 149.8 | 87.2 | - | - | 44.5 | 0.961 | 0.3 | 74.9 | 29 | 9411 |
| off-centre | full | 4 | inset composited | 0 | - | 1354.6 | 1 | - | - | - | 519.7 | 149.8 | 87.2 | 46.2 | 0.975 | 43.8 | 0.954 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.7 | 0.999 | 53.7 | 0.994 | 0.0 | 0.0 | 0 | 2848 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 415.4 | 415.4 | 46.6 | - | - | 51.4 | 56.0 | 0.997 | 47.2 | 0.976 | no depth | no depth | 100 | 0 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 10 | 758.9 | 2 | 591.8 | 929.1 | 236.5 | - | - | 71.7 | 58.5 | 0.998 | 49.5 | 0.987 | 0.3 | 0.8 | 46 | 1545 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 233.2 | 1 | - | - | - | 128.0 | 44.2 | 27.9 | - | - | 50.4 | 0.989 | 0.2 | 0.5 | 30 | 1982 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 233.2 | 1 | - | - | - | 128.0 | 44.2 | 27.9 | 59.2 | 0.999 | 50.5 | 0.989 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 47.8 | 0.979 | 44.6 | 0.958 | 0.0 | 0.0 | 0 | 38307 |
| close-up | full | 1 | whole level | 1 | 1 | 258.5 | 1 | 432.6 | 432.6 | 41.3 | - | - | 51.4 | 38.3 | 0.878 | 34.9 | 0.695 | no depth | no depth | 100 | 0 |
| close-up | full | 2 | blocks | 0-2 | 10 | 618.9 | 1 | 745.9 | 745.9 | 158.2 | - | - | 187.1 | 39.3 | 0.891 | 35.4 | 0.710 | no depth | no depth | 91 | 3589 |
| close-up | full | 4 | inset alone | 0 | - | 1703.0 | 1 | - | - | - | 760.4 | 277.5 | 196.4 | - | - | 40.1 | 0.914 | 0.3 | 207.4 | 27 | 27899 |
| close-up | full | 4 | inset composited | 0 | - | 1703.0 | 1 | - | - | - | 760.4 | 277.5 | 196.4 | 39.9 | 0.910 | 39.0 | 0.886 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.1 | 1.000 | 55.4 | 0.996 | 0.0 | 0.0 | 0 | 1908 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 258.5 | 1 | 503.5 | 503.5 | 38.7 | - | - | 51.4 | 58.8 | 0.999 | 49.1 | 0.986 | no depth | no depth | 100 | 0 |
| close-up | crop | 3 | blocks + crop | 0-1 | 8 | 725.4 | 2 | 768.0 | 1102.9 | 227.9 | - | - | 65.7 | 62.4 | 0.999 | 52.6 | 0.993 | 0.2 | 0.6 | 32 | 1299 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 33.1 | 1 | - | - | - | 37.7 | 25.6 | 21.1 | - | - | 52.6 | 0.993 | 0.1 | 0.4 | 32 | 1293 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 33.1 | 1 | - | - | - | 37.7 | 25.6 | 21.1 | 62.3 | 0.999 | 52.6 | 0.993 | - | - | - | - |

## hcg44: 700 x 700 x 158 (hgc44_3axes.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 64 MiB; threshold 0.0009, ramps to 0.006; OS cache warm (the cube and its pyramid were just written or read); load average 2.4 at the start, 1.8 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 64.7 | 1.000 | 55.6 | 0.997 | 0.0 | 0.0 | 0 | 3354 |
| centre | full | 1 | whole level | 1 | 1 | 38.3 | 1 | 305.4 | 305.4 | 25.8 | - | - | 61.9 | 57.9 | 0.999 | 48.5 | 0.995 | 0.3 | 1.0 | 29 | 2387 |
| centre | full | 2 | blocks | 0-2 | 7 | 99.5 | 1 | 394.0 | 394.0 | 135.5 | - | - | 64.5 | 58.8 | 0.999 | 53.7 | 0.996 | 0.1 | 0.2 | 11 | 2985 |
| centre | full | 4 | inset alone | 0 | - | 214.2 | 1 | - | - | - | 129.5 | 49.6 | 21.3 | - | - | 55.2 | 0.997 | 0.2 | 0.5 | 2 | 3271 |
| centre | full | 4 | inset composited | 0 | - | 214.2 | 1 | - | - | - | 129.5 | 49.6 | 21.3 | 59.2 | 1.000 | 54.9 | 0.997 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 66.6 | 1.000 | 56.9 | 0.998 | 0.0 | 0.0 | 0 | 2503 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 38.3 | 1 | 310.3 | 310.3 | 23.7 | - | - | 59.6 | 59.4 | 1.000 | 49.6 | 0.997 | 0.3 | 1.0 | 24 | 1914 |
| centre | crop | 3 | blocks + crop | 0-2 | 7 | 99.5 | 1 | 372.5 | 372.5 | 120.6 | - | - | 61.6 | 65.8 | 1.000 | 56.0 | 0.997 | 0.1 | 0.2 | 6 | 2358 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 38.8 | 1 | - | - | - | 39.1 | 22.1 | 17.7 | - | - | 56.2 | 0.998 | 0.2 | 0.4 | 2 | 2460 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 38.8 | 1 | - | - | - | 39.1 | 22.1 | 17.7 | 65.9 | 1.000 | 56.2 | 0.998 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.4 | 1.000 | 57.8 | 0.998 | 0.0 | 0.0 | 0 | 2301 |
| off-centre | full | 1 | whole level | 1 | 1 | 38.3 | 1 | 307.7 | 307.7 | 25.7 | - | - | 61.7 | 57.8 | 0.999 | 50.1 | 0.997 | 0.3 | 1.1 | 25 | 1719 |
| off-centre | full | 2 | blocks | 0-2 | 7 | 99.5 | 1 | 402.1 | 402.1 | 130.5 | - | - | 64.5 | 57.6 | 0.999 | 54.9 | 0.998 | 0.1 | 0.4 | 13 | 2003 |
| off-centre | full | 4 | inset alone | 0 | - | 135.0 | 1 | - | - | - | 84.0 | 36.1 | 17.2 | - | - | 56.4 | 0.998 | 0.2 | 0.5 | 2 | 2251 |
| off-centre | full | 4 | inset composited | 0 | - | 135.0 | 1 | - | - | - | 84.0 | 36.1 | 17.2 | 58.0 | 0.999 | 57.0 | 0.998 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 69.3 | 1.000 | 59.9 | 0.999 | 0.0 | 0.0 | 0 | 1255 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 38.3 | 1 | 305.4 | 305.4 | 24.1 | - | - | 56.1 | 61.9 | 1.000 | 52.4 | 0.999 | 0.3 | 1.1 | 18 | 1024 |
| off-centre | crop | 3 | blocks + crop | 0-2 | 5 | 99.8 | 1 | 352.3 | 352.3 | 96.5 | - | - | 56.8 | 67.9 | 1.000 | 58.5 | 0.999 | 0.1 | 0.2 | 11 | 1115 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 34.9 | 1 | - | - | - | 32.8 | 18.0 | 12.8 | - | - | 58.3 | 0.999 | 0.2 | 0.4 | 1 | 1238 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 34.9 | 1 | - | - | - | 32.8 | 18.0 | 12.8 | 68.2 | 1.000 | 58.9 | 0.999 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 55.2 | 0.997 | 0.0 | 0.0 | 0 | 8442 |
| close-up | full | 1 | whole level | 1 | 1 | 38.3 | 1 | 309.4 | 309.4 | 30.7 | - | - | 83.6 | 52.0 | 0.998 | 44.8 | 0.992 | 0.3 | 1.0 | 23 | 6465 |
| close-up | full | 2 | blocks | 0-2 | 7 | 99.5 | 1 | 411.6 | 411.6 | 145.1 | - | - | 91.3 | 51.6 | 0.999 | 55.2 | 0.997 | 0.0 | 0.1 | 1 | 8396 |
| close-up | full | 4 | inset alone | 0 | - | 60.5 | 1 | - | - | - | 62.1 | 41.7 | 32.4 | - | - | 53.7 | 0.996 | 0.2 | 0.5 | 2 | 8301 |
| close-up | full | 4 | inset composited | 0 | - | 60.5 | 1 | - | - | - | 62.1 | 41.7 | 32.4 | 51.6 | 0.999 | 55.3 | 0.997 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 72.1 | 1.000 | 62.3 | 0.999 | 0.0 | 0.0 | 0 | 1637 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 38.3 | 1 | 310.2 | 310.2 | 28.3 | - | - | 54.9 | 61.5 | 1.000 | 51.8 | 0.997 | 0.4 | 1.3 | 40 | 984 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 94.6 | 1 | 349.2 | 349.2 | 90.5 | - | - | 57.1 | 71.8 | 1.000 | 62.1 | 0.999 | 0.0 | 0.1 | 0 | 1635 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 5.1 | 1 | - | - | - | 20.2 | 17.3 | 12.7 | - | - | 61.4 | 0.999 | 0.2 | 0.4 | 2 | 1605 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 5.1 | 1 | - | - | - | 20.2 | 17.3 | 12.7 | 71.3 | 1.000 | 61.5 | 0.999 | - | - | - | - |

## hidisc: 1024 x 1024 x 256 (hidisc_1024x1024x256.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 256 MiB; threshold 0.1, ramps to 1.5; OS cache warm (the cube and its pyramid were just written or read); load average 1.5 at the start, 1.6 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.7 | 0.996 | 44.9 | 0.973 | 0.0 | 0.0 | 0 | 97950 |
| centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 336.9 | 336.9 | 33.2 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 | 8 | 90385 |
| centre | full | 2 | blocks | 0-1 | 7 | 377.8 | 1 | 539.4 | 539.4 | 159.0 | - | - | 279.9 | 51.2 | 0.995 | 42.2 | 0.967 | 0.3 | 1.3 | 6 | 92114 |
| centre | full | 4 | inset alone | 0 | - | 724.8 | 1 | - | - | - | 337.3 | 99.5 | 249.1 | - | - | 44.4 | 0.970 | 0.2 | 0.5 | 0 | 97476 |
| centre | full | 4 | inset composited | 0 | - | 724.8 | 1 | - | - | - | 337.3 | 99.5 | 249.1 | 53.1 | 0.996 | 44.5 | 0.972 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.5 | 0.998 | 45.8 | 0.980 | 0.0 | 0.0 | 0 | 88865 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 336.3 | 336.3 | 30.2 | - | - | 227.0 | 51.4 | 0.997 | 41.7 | 0.971 | 0.3 | 1.1 | 6 | 83171 |
| centre | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 500.6 | 500.6 | 149.2 | - | - | 240.1 | 54.4 | 0.998 | 44.7 | 0.979 | 0.1 | 0.9 | 1 | 87952 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 131.0 | 1 | - | - | - | 93.5 | 36.6 | 221.8 | - | - | 45.0 | 0.976 | 0.2 | 0.5 | 0 | 88432 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 131.0 | 1 | - | - | - | 93.5 | 36.6 | 221.8 | 54.9 | 0.998 | 45.2 | 0.978 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.5 | 0.996 | 48.8 | 0.988 | 0.0 | 0.0 | 0 | 40439 |
| off-centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 337.7 | 337.7 | 30.7 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 | 7 | 37615 |
| off-centre | full | 2 | blocks | 0-1 | 7 | 377.8 | 1 | 538.0 | 538.0 | 165.9 | - | - | 296.1 | 51.0 | 0.995 | 45.7 | 0.985 | 0.7 | 1.4 | 7 | 37657 |
| off-centre | full | 4 | inset alone | 0 | - | 470.7 | 1 | - | - | - | 215.6 | 68.1 | 112.3 | - | - | 47.0 | 0.985 | 0.2 | 0.5 | 0 | 40272 |
| off-centre | full | 4 | inset composited | 0 | - | 470.7 | 1 | - | - | - | 215.6 | 68.1 | 112.3 | 51.7 | 0.995 | 47.9 | 0.988 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.999 | 49.7 | 0.990 | 0.0 | 0.0 | 0 | 29708 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 334.2 | 334.2 | 28.8 | - | - | 131.2 | 55.2 | 0.998 | 46.1 | 0.987 | 0.4 | 1.1 | 8 | 27426 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 4 | 335.9 | 1 | 472.8 | 472.8 | 105.4 | - | - | 135.9 | 58.5 | 0.999 | 49.4 | 0.989 | 0.1 | 0.4 | 1 | 29272 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 118.0 | 1 | - | - | - | 74.7 | 31.6 | 87.3 | - | - | 47.4 | 0.987 | 0.2 | 0.5 | 1 | 29492 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 118.0 | 1 | - | - | - | 74.7 | 31.6 | 87.3 | 58.5 | 0.999 | 49.5 | 0.990 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 50.1 | 0.991 | 45.0 | 0.976 | 0.0 | 0.0 | 0 | 191044 |
| close-up | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 352.9 | 352.9 | 45.6 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 | 2 | 186396 |
| close-up | full | 2 | blocks | 0-1 | 7 | 377.8 | 1 | 564.8 | 564.8 | 214.8 | - | - | 918.8 | 45.9 | 0.984 | 39.8 | 0.959 | 0.3 | 1.0 | 2 | 187085 |
| close-up | full | 4 | inset alone | 0 | - | 221.5 | 1 | - | - | - | 149.1 | 74.2 | 409.1 | - | - | 43.3 | 0.969 | 0.2 | 0.5 | 0 | 190748 |
| close-up | full | 4 | inset composited | 0 | - | 221.5 | 1 | - | - | - | 149.1 | 74.2 | 409.1 | 47.2 | 0.986 | 43.7 | 0.971 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.5 | 0.999 | 47.9 | 0.988 | 0.0 | 0.0 | 0 | 90562 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 335.6 | 335.6 | 34.1 | - | - | 240.8 | 50.2 | 0.997 | 40.6 | 0.977 | 0.3 | 0.9 | 2 | 88677 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 504.0 | 504.0 | 112.5 | - | - | 244.0 | 53.5 | 0.998 | 43.9 | 0.984 | 0.1 | 0.9 | 1 | 90069 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 17.1 | 1 | - | - | - | 28.2 | 23.7 | 204.6 | - | - | 46.0 | 0.985 | 0.1 | 0.4 | 0 | 90313 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 17.1 | 1 | - | - | - | 28.2 | 23.7 | 204.6 | 55.8 | 0.998 | 46.2 | 0.986 | - | - | - | - |

## hidisc-b16: 1024 x 1024 x 256 (hidisc_1024x1024x256.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 256 MiB; threshold 0.1, ramps to 1.5; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read); load average 4.4 at the start, 9.4 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.7 | 0.996 | 44.9 | 0.973 | 0.0 | 0.0 | 0 | 97950 |
| centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 377.3 | 377.3 | 36.9 | - | - | 272.4 | 50.4 | 0.995 | 41.4 | 0.965 | 0.4 | 1.1 | 8 | 90385 |
| centre | full | 2 | blocks | 0-1 | 10 | 378.3 | 1 | 648.9 | 648.9 | 251.2 | - | - | 281.0 | 51.7 | 0.995 | 42.9 | 0.968 | 0.1 | 1.1 | 5 | 93184 |
| centre | full | 4 | inset alone | 0 | - | 724.8 | 1 | - | - | - | 383.0 | 132.1 | 249.1 | - | - | 44.4 | 0.970 | 0.2 | 0.5 | 0 | 97476 |
| centre | full | 4 | inset composited | 0 | - | 724.8 | 1 | - | - | - | 383.0 | 132.1 | 249.1 | 53.0 | 0.996 | 44.6 | 0.972 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.5 | 0.998 | 45.8 | 0.980 | 0.0 | 0.0 | 0 | 88865 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 391.7 | 391.7 | 29.6 | - | - | 227.0 | 51.4 | 0.997 | 41.7 | 0.971 | 0.3 | 1.1 | 6 | 83171 |
| centre | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 1013.7 | 1013.7 | 151.6 | - | - | 240.1 | 54.4 | 0.998 | 44.7 | 0.979 | 0.1 | 0.9 | 1 | 87952 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 131.0 | 1 | - | - | - | 98.2 | 38.6 | 221.8 | - | - | 45.0 | 0.976 | 0.2 | 0.5 | 0 | 88432 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 131.0 | 1 | - | - | - | 98.2 | 38.6 | 221.8 | 54.9 | 0.998 | 45.2 | 0.978 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 53.5 | 0.996 | 48.8 | 0.988 | 0.0 | 0.0 | 0 | 40439 |
| off-centre | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 336.1 | 336.1 | 31.9 | - | - | 288.6 | 50.2 | 0.994 | 45.6 | 0.985 | 0.4 | 1.1 | 7 | 37615 |
| off-centre | full | 2 | blocks | 0-1 | 10 | 378.3 | 1 | 570.8 | 570.8 | 206.8 | - | - | 296.8 | 51.6 | 0.995 | 47.0 | 0.986 | 0.2 | 1.3 | 5 | 38538 |
| off-centre | full | 4 | inset alone | 0 | - | 470.7 | 1 | - | - | - | 216.0 | 64.9 | 112.3 | - | - | 47.0 | 0.985 | 0.2 | 0.5 | 0 | 40272 |
| off-centre | full | 4 | inset composited | 0 | - | 470.7 | 1 | - | - | - | 216.0 | 64.9 | 112.3 | 52.0 | 0.995 | 48.5 | 0.988 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.999 | 49.7 | 0.990 | 0.0 | 0.0 | 0 | 29708 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 353.0 | 353.0 | 28.8 | - | - | 131.2 | 55.2 | 0.998 | 46.1 | 0.987 | 0.4 | 1.1 | 8 | 27426 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 4 | 335.9 | 1 | 658.7 | 658.7 | 109.1 | - | - | 135.9 | 58.5 | 0.999 | 49.4 | 0.989 | 0.1 | 0.4 | 1 | 29272 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 118.0 | 1 | - | - | - | 103.8 | 37.4 | 87.3 | - | - | 47.4 | 0.987 | 0.2 | 0.5 | 1 | 29492 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 118.0 | 1 | - | - | - | 103.8 | 37.4 | 87.3 | 58.5 | 0.999 | 49.5 | 0.990 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 50.1 | 0.991 | 45.0 | 0.976 | 0.0 | 0.0 | 0 | 191044 |
| close-up | full | 1 | whole level | 1 | 1 | 131.0 | 1 | 358.6 | 358.6 | 55.9 | - | - | 891.9 | 45.0 | 0.983 | 38.7 | 0.955 | 0.3 | 0.9 | 2 | 186396 |
| close-up | full | 2 | blocks | 0-1 | 10 | 378.3 | 1 | 652.7 | 652.7 | 268.0 | - | - | 927.3 | 46.8 | 0.986 | 41.1 | 0.964 | 0.1 | 0.9 | 2 | 187991 |
| close-up | full | 4 | inset alone | 0 | - | 221.5 | 1 | - | - | - | 159.1 | 77.7 | 409.1 | - | - | 43.3 | 0.969 | 0.2 | 0.5 | 0 | 190748 |
| close-up | full | 4 | inset composited | 0 | - | 221.5 | 1 | - | - | - | 159.1 | 77.7 | 409.1 | 47.7 | 0.986 | 44.1 | 0.972 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.5 | 0.999 | 47.9 | 0.988 | 0.0 | 0.0 | 0 | 90562 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 131.0 | 1 | 387.6 | 387.6 | 39.2 | - | - | 240.8 | 50.2 | 0.997 | 40.6 | 0.977 | 0.3 | 0.9 | 2 | 88677 |
| close-up | crop | 3 | blocks + crop | 0-1 | 4 | 360.6 | 1 | 622.3 | 622.3 | 136.3 | - | - | 244.0 | 53.5 | 0.998 | 43.9 | 0.984 | 0.1 | 0.9 | 1 | 90069 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 17.1 | 1 | - | - | - | 50.9 | 42.9 | 204.6 | - | - | 46.0 | 0.985 | 0.1 | 0.4 | 0 | 90313 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 17.1 | 1 | - | - | - | 50.9 | 42.9 | 204.6 | 55.8 | 0.998 | 46.2 | 0.986 | - | - | - | - |

## large: 2000 x 2000 x 520 (large_2000x2000x520.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 5, ramps to 15; OS cache warm (the cube and its pyramid were just written or read); load average 1.9 at the start, 2.1 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.7 | 0.999 | 50.0 | 0.995 | 0.0 | 0.0 | 0 | 24623 |
| centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 1163.2 | 1163.2 | 35.7 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 1014.3 | 1014.3 | 67.3 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 4 | inset alone | 1 | - | 709.2 | 1 | - | - | - | 375.0 | 91.9 | 61.4 | - | - | 39.6 | 0.970 | 0.5 | 2.4 | 12 | 21690 |
| centre | full | 4 | inset composited | 1 | - | 709.2 | 1 | - | - | - | 375.0 | 91.9 | 61.4 | 46.6 | 0.995 | 39.9 | 0.971 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 60.2 | 1.000 | 50.8 | 0.996 | 0.0 | 0.0 | 0 | 19697 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 899.1 | 899.1 | 25.7 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 904.8 | 904.8 | 55.5 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 1003.5 | 1 | - | - | - | 464.3 | 91.4 | 59.5 | - | - | 47.6 | 0.993 | 0.2 | 0.6 | 1 | 19590 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 1003.5 | 1 | - | - | - | 464.3 | 91.4 | 59.5 | 56.7 | 0.999 | 47.8 | 0.993 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.9 | 0.999 | 59.1 | 0.999 | 0.0 | 0.0 | 0 | 3069 |
| off-centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 905.6 | 905.6 | 32.9 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 871.5 | 871.5 | 64.9 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 4 | inset alone | 0 | - | 3496.7 | 1 | - | - | - | 2184.8 | 189.3 | 17.0 | - | - | 57.3 | 0.999 | 0.3 | 0.9 | 2 | 3003 |
| off-centre | full | 4 | inset composited | 0 | - | 3496.7 | 1 | - | - | - | 2184.8 | 189.3 | 17.0 | 45.7 | 0.994 | 55.8 | 0.999 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 68.0 | 1.000 | 59.8 | 0.999 | 0.0 | 0.0 | 0 | 2206 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 895.5 | 895.5 | 30.5 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 890.5 | 890.5 | 53.7 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 903.3 | 1 | - | - | - | 360.2 | 70.0 | 14.7 | - | - | 57.9 | 0.999 | 0.3 | 0.9 | 2 | 2168 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 903.3 | 1 | - | - | - | 360.2 | 70.0 | 14.7 | 63.6 | 1.000 | 57.0 | 0.999 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 51.6 | 0.997 | 51.5 | 0.996 | 0.0 | 0.0 | 0 | 20100 |
| close-up | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 920.3 | 920.3 | 41.6 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.7 | 3.7 | 21 | 15942 |
| close-up | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 870.4 | 870.4 | 97.6 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.7 | 3.7 | 21 | 15942 |
| close-up | full | 4 | inset alone | 0 | - | 1634.9 | 1 | - | - | - | 655.4 | 167.2 | 60.7 | - | - | 50.2 | 0.995 | 0.2 | 0.5 | 1 | 19835 |
| close-up | full | 4 | inset composited | 0 | - | 1634.9 | 1 | - | - | - | 655.4 | 167.2 | 60.7 | 41.0 | 0.976 | 47.8 | 0.991 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.4 | 1.000 | 53.7 | 0.998 | 0.0 | 0.0 | 0 | 10907 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 897.8 | 897.8 | 33.7 | - | - | 79.3 | 52.1 | 0.998 | 43.1 | 0.986 | 0.6 | 4.2 | 21 | 8577 |
| close-up | crop | 3 | blocks + crop | 0-1 | 8 | 1527.5 | 1 | 940.9 | 940.9 | 283.2 | - | - | 82.4 | 53.5 | 0.999 | 43.9 | 0.988 | 0.7 | 4.2 | 18 | 8972 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 126.9 | 1 | - | - | - | 69.9 | 31.9 | 38.0 | - | - | 52.7 | 0.997 | 0.2 | 0.6 | 1 | 10752 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 126.9 | 1 | - | - | - | 69.9 | 31.9 | 38.0 | 61.6 | 1.000 | 52.8 | 0.997 | - | - | - | - |

## large-b32: 2000 x 2000 x 520 (large_2000x2000x520.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 5, ramps to 15; VISIVO_XR_MAX_BLOCKS=32; OS cache warm (the cube and its pyramid were just written or read); load average 9.4 at the start, 16.0 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.7 | 0.999 | 50.0 | 0.995 | 0.0 | 0.0 | 0 | 24623 |
| centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 2043.8 | 2043.8 | 44.3 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 1440.0 | 1440.0 | 85.1 | - | - | 120.6 | 46.6 | 0.995 | 39.9 | 0.971 | 0.6 | 2.5 | 12 | 21695 |
| centre | full | 4 | inset alone | 1 | - | 709.2 | 1 | - | - | - | 396.1 | 97.4 | 61.4 | - | - | 39.6 | 0.970 | 0.5 | 2.4 | 12 | 21690 |
| centre | full | 4 | inset composited | 1 | - | 709.2 | 1 | - | - | - | 396.1 | 97.4 | 61.4 | 46.6 | 0.995 | 39.9 | 0.971 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 60.2 | 1.000 | 50.8 | 0.996 | 0.0 | 0.0 | 0 | 19697 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 1059.5 | 1059.5 | 27.3 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 1592.2 | 1592.2 | 58.5 | - | - | 91.3 | 50.8 | 0.997 | 41.3 | 0.977 | 0.6 | 2.7 | 11 | 17603 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 1003.5 | 1 | - | - | - | 499.0 | 87.6 | 59.5 | - | - | 47.6 | 0.993 | 0.2 | 0.6 | 1 | 19590 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 1003.5 | 1 | - | - | - | 499.0 | 87.6 | 59.5 | 56.7 | 0.999 | 47.8 | 0.993 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.9 | 0.999 | 59.1 | 0.999 | 0.0 | 0.0 | 0 | 3069 |
| off-centre | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 2527.0 | 2527.0 | 192.9 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 2 | blocks | 1 | 1 | 1003.5 | 1 | 1409.8 | 1409.8 | 415.2 | - | - | 131.7 | 45.5 | 0.994 | 47.8 | 0.996 | 0.9 | 3.8 | 30 | 2142 |
| off-centre | full | 4 | inset alone | 0 | - | 3496.7 | 1 | - | - | - | 2594.5 | 609.2 | 17.0 | - | - | 57.3 | 0.999 | 0.3 | 0.9 | 2 | 3003 |
| off-centre | full | 4 | inset composited | 0 | - | 3496.7 | 1 | - | - | - | 2594.5 | 609.2 | 17.0 | 45.7 | 0.994 | 55.8 | 0.999 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 68.0 | 1.000 | 59.8 | 0.999 | 0.0 | 0.0 | 0 | 2206 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 1119.1 | 1119.1 | 219.3 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 3 | blocks + crop | 1 | 1 | 1003.5 | 1 | 957.8 | 957.8 | 717.4 | - | - | 58.4 | 57.3 | 1.000 | 48.8 | 0.997 | 0.9 | 3.8 | 29 | 1576 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 903.3 | 1 | - | - | - | 850.2 | 77.6 | 14.7 | - | - | 57.9 | 0.999 | 0.3 | 0.9 | 2 | 2168 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 903.3 | 1 | - | - | - | 850.2 | 77.6 | 14.7 | 63.6 | 1.000 | 57.0 | 0.999 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 51.6 | 0.997 | 51.5 | 0.996 | 0.0 | 0.0 | 0 | 20100 |
| close-up | full | 1 | whole level | 1 | 1 | 1003.5 | 1 | 1015.5 | 1015.5 | 54.7 | - | - | 340.2 | 40.7 | 0.974 | 40.9 | 0.971 | 0.7 | 3.7 | 21 | 15942 |
| close-up | full | 2 | blocks | 0-2 | 32 | 2263.2 | 5 | 1554.2 | 3300.2 | 982.2 | - | - | 371.6 | 42.0 | 0.984 | 42.2 | 0.980 | 0.7 | 3.7 | 16 | 16843 |
| close-up | full | 4 | inset alone | 0 | - | 1634.9 | 1 | - | - | - | 1125.9 | 256.5 | 60.7 | - | - | 50.2 | 0.995 | 0.2 | 0.5 | 1 | 19835 |
| close-up | full | 4 | inset composited | 0 | - | 1634.9 | 1 | - | - | - | 1125.9 | 256.5 | 60.7 | 42.4 | 0.986 | 50.7 | 0.995 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.4 | 1.000 | 53.7 | 0.998 | 0.0 | 0.0 | 0 | 10907 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 1003.5 | 1 | 1040.5 | 1040.5 | 41.8 | - | - | 79.3 | 52.1 | 0.998 | 43.1 | 0.986 | 0.6 | 4.2 | 21 | 8577 |
| close-up | crop | 3 | blocks + crop | 0 | 18 | 2182.7 | 4 | 1509.9 | 2808.4 | 634.3 | - | - | 88.0 | 61.5 | 1.000 | 52.8 | 0.997 | 0.4 | 1.0 | 1 | 10757 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 126.9 | 1 | - | - | - | 84.1 | 33.8 | 38.0 | - | - | 52.7 | 0.997 | 0.2 | 0.6 | 1 | 10752 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 126.9 | 1 | - | - | - | 84.1 | 33.8 | 38.0 | 61.6 | 1.000 | 52.9 | 0.997 | - | - | - | - |

## multiscale: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; OS cache warm (the cube and its pyramid were just written or read); load average 1.6 at the start, 1.9 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 | 0 | 176539 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 645.2 | 645.2 | 62.9 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 588.0 | 588.0 | 123.7 | - | - | 1480.3 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 214.5 | 77.6 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 37.3 | 9 | 160311 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 214.5 | 77.6 | 322.1 | 37.1 | 0.957 | 35.2 | 0.930 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 | 0 | 39403 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 590.9 | 590.9 | 38.6 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 | 12 | 34587 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 833.9 | 833.9 | 191.1 | - | - | 204.2 | 54.9 | 0.996 | 45.7 | 0.970 | 0.2 | 0.8 | 1 | 39118 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 274.8 | 107.2 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 | 1 | 39103 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 274.8 | 107.2 | 130.2 | 54.9 | 0.997 | 45.8 | 0.972 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 | 0 | 73250 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 583.6 | 583.6 | 54.8 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 577.1 | 577.1 | 111.4 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 904.6 | 247.0 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 | 1 | 72636 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 904.6 | 247.0 | 210.5 | 38.9 | 0.970 | 42.8 | 0.962 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 | 0 | 20387 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 565.0 | 565.0 | 35.1 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.6 | 9 | 18623 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 835.8 | 835.8 | 194.6 | - | - | 140.9 | 56.3 | 0.997 | 47.3 | 0.978 | 0.3 | 1.0 | 1 | 20245 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 233.8 | 86.3 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 | 1 | 20237 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 233.8 | 86.3 | 82.2 | 56.1 | 0.997 | 47.0 | 0.978 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 | 0 | 66536 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 603.6 | 603.6 | 65.7 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 601.0 | 601.0 | 133.8 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 798.4 | 248.8 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 2.8 | 4 | 64071 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 798.4 | 248.8 | 181.0 | 34.6 | 0.922 | 43.6 | 0.968 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 | 0 | 8093 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 569.7 | 569.7 | 41.4 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.8 | 8 | 7478 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 832.5 | 832.5 | 162.9 | - | - | 83.0 | 61.8 | 0.999 | 52.4 | 0.993 | 0.3 | 0.7 | 1 | 8031 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 62.8 | 41.8 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 | 1 | 8039 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 62.8 | 41.8 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - | - | - |

## multiscale-b16: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; VISIVO_XR_MAX_BLOCKS=16; OS cache warm (the cube and its pyramid were just written or read); load average 16.0 at the start, 13.2 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 | 0 | 176539 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 713.7 | 713.7 | 67.1 | - | - | 1480.3 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 2 | blocks | 0-1 | 15 | 1500.7 | 3 | 795.2 | 1692.1 | 464.1 | - | - | 1584.2 | 39.7 | 0.968 | 39.5 | 0.952 | 0.3 | 2.1 | 3 | 170777 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 230.6 | 88.3 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 37.3 | 9 | 160311 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 230.6 | 88.3 | 322.1 | 39.1 | 0.966 | 36.0 | 0.936 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 | 0 | 39403 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 702.6 | 702.6 | 56.1 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 | 12 | 34587 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 876.7 | 1349.6 | 374.1 | - | - | 204.2 | 54.9 | 0.996 | 45.7 | 0.970 | 0.2 | 0.8 | 1 | 39118 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 945.3 | 313.1 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 | 1 | 39103 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 945.3 | 313.1 | 130.2 | 54.9 | 0.997 | 45.8 | 0.972 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 | 0 | 73250 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 630.5 | 630.5 | 56.4 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 2 | blocks | 0-1 | 15 | 1500.7 | 2 | 770.6 | 1601.0 | 407.2 | - | - | 1175.9 | 39.5 | 0.972 | 36.8 | 0.940 | 2.2 | 26.6 | 14 | 62886 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 935.2 | 291.3 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 | 1 | 72636 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 935.2 | 291.3 | 210.5 | 40.3 | 0.974 | 42.9 | 0.963 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 | 0 | 20387 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 792.9 | 792.9 | 37.5 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.6 | 9 | 18623 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 894.0 | 1306.7 | 200.5 | - | - | 140.9 | 56.3 | 0.997 | 47.3 | 0.978 | 0.3 | 1.0 | 1 | 20245 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 261.8 | 112.1 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 | 1 | 20237 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 261.8 | 112.1 | 82.2 | 56.1 | 0.997 | 47.0 | 0.978 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 | 0 | 66536 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 646.8 | 646.8 | 79.3 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 2 | blocks | 0-1 | 15 | 1500.7 | 3 | 936.8 | 2045.0 | 290.1 | - | - | 1581.0 | 35.6 | 0.935 | 39.6 | 0.959 | 0.4 | 6.1 | 15 | 56392 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 1035.2 | 429.4 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 2.8 | 4 | 64071 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 1035.2 | 429.4 | 181.0 | 35.8 | 0.936 | 43.8 | 0.969 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 | 0 | 8093 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 1305.5 | 1305.5 | 42.8 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.8 | 8 | 7478 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 834.4 | 1229.1 | 189.4 | - | - | 83.0 | 61.8 | 0.999 | 52.4 | 0.993 | 0.3 | 0.7 | 1 | 8031 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 72.2 | 46.1 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 | 1 | 8039 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 72.2 | 46.1 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - | - | - |

## multiscale-eye1680: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; OS cache warm (the cube and its pyramid were just written or read); load average 2.0 at the start, 1.9 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 49.4 | 0.988 | 45.8 | 0.975 | 0.0 | 0.0 | 0 | 474944 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 723.2 | 723.2 | 127.9 | - | - | 3699.8 | 37.0 | 0.959 | 35.1 | 0.930 | 1.1 | 38.2 | 9 | 431056 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 662.3 | 662.3 | 257.1 | - | - | 3699.8 | 37.0 | 0.959 | 35.1 | 0.930 | 1.1 | 38.2 | 9 | 431056 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 302.7 | 166.3 | 800.6 | - | - | 35.0 | 0.928 | 0.5 | 37.3 | 9 | 431223 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 302.7 | 166.3 | 800.6 | 37.0 | 0.959 | 35.1 | 0.931 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 57.2 | 0.998 | 48.1 | 0.983 | 0.0 | 0.0 | 0 | 106082 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 619.6 | 619.6 | 79.1 | - | - | 423.4 | 49.5 | 0.996 | 41.0 | 0.973 | 0.6 | 5.2 | 12 | 92977 |
| centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 2 | 775.1 | 1218.8 | 399.0 | - | - | 475.2 | 56.9 | 0.998 | 47.8 | 0.983 | 0.3 | 0.8 | 1 | 105148 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 387.1 | 226.0 | 293.7 | - | - | 47.1 | 0.982 | 0.2 | 0.6 | 1 | 105207 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 387.1 | 226.0 | 293.7 | 56.7 | 0.998 | 47.6 | 0.983 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 49.9 | 0.989 | 46.3 | 0.975 | 0.0 | 0.0 | 0 | 197416 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 650.1 | 650.1 | 114.0 | - | - | 2752.8 | 38.3 | 0.971 | 36.8 | 0.948 | 2.2 | 26.8 | 14 | 169243 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 642.0 | 642.0 | 230.3 | - | - | 2752.8 | 38.3 | 0.971 | 36.8 | 0.948 | 2.2 | 26.8 | 14 | 169243 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 1159.9 | 508.3 | 491.9 | - | - | 45.1 | 0.973 | 0.3 | 5.1 | 1 | 195728 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 1159.9 | 508.3 | 491.9 | 38.9 | 0.973 | 43.7 | 0.973 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 58.7 | 0.998 | 49.6 | 0.987 | 0.0 | 0.0 | 0 | 54985 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 614.3 | 614.3 | 73.2 | - | - | 296.8 | 52.5 | 0.998 | 43.7 | 0.983 | 0.7 | 6.8 | 9 | 50248 |
| off-centre | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 939.8 | 939.8 | 191.7 | - | - | 322.0 | 58.5 | 0.998 | 49.4 | 0.987 | 0.3 | 0.9 | 1 | 54621 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 320.4 | 174.1 | 178.1 | - | - | 48.3 | 0.986 | 0.2 | 0.8 | 1 | 54674 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 320.4 | 174.1 | 178.1 | 57.9 | 0.998 | 48.8 | 0.987 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.7 | 0.986 | 47.6 | 0.982 | 0.0 | 0.0 | 0 | 179251 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 697.0 | 697.0 | 145.6 | - | - | 3365.1 | 34.5 | 0.925 | 39.5 | 0.964 | 0.6 | 196.9 | 24 | 136960 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 675.5 | 675.5 | 146.3 | - | - | 3365.1 | 34.5 | 0.925 | 39.5 | 0.964 | 0.6 | 196.9 | 24 | 136960 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 1109.5 | 556.1 | 415.9 | - | - | 46.6 | 0.980 | 0.3 | 2.9 | 4 | 172542 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 1109.5 | 556.1 | 415.9 | 34.6 | 0.927 | 44.7 | 0.979 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 65.0 | 1.000 | 55.5 | 0.997 | 0.0 | 0.0 | 0 | 21876 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 625.2 | 625.2 | 89.8 | - | - | 197.4 | 54.8 | 0.999 | 45.4 | 0.995 | 0.4 | 2.9 | 7 | 20244 |
| close-up | crop | 3 | blocks + crop | 0 | 8 | 1042.1 | 1 | 963.3 | 963.3 | 376.6 | - | - | 201.7 | 64.6 | 1.000 | 55.1 | 0.997 | 0.3 | 0.7 | 1 | 21686 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 112.1 | 91.1 | 78.1 | - | - | 54.7 | 0.996 | 0.2 | 0.4 | 1 | 21706 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 112.1 | 91.1 | 78.1 | 64.5 | 1.000 | 55.0 | 0.997 | - | - | - | - |

## multiscale-n128b24: 1024 x 1024 x 1024 (multiscale_1024x1024x1024.fits)

Apple M5 Max, 18 cores, 64 GiB; GPU budget 2048 MiB; threshold 0.1, ramps to 1; VISIVO_RENDER_OOC_NODE=128 VISIVO_XR_MAX_BLOCKS=24; OS cache warm (the cube and its pyramid were just written or read); load average 13.2 at the start, 14.7 at the end.

| pose | view | cond | frame | level | blocks | read MB | frames | first ms | settled ms | revisit ms | inset ms | inset again ms | KB/frame | frame PSNR | frame SSIM | rect PSNR | rect SSIM | depth med (vox) | depth p95 (vox) | depth missing % | depth n |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.0 | 0.984 | 44.5 | 0.968 | 0.0 | 0.0 | 0 | 176539 |
| centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 815.0 | 815.0 | 70.1 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 850.0 | 850.0 | 136.3 | - | - | 1480.2 | 37.1 | 0.956 | 35.1 | 0.928 | 1.1 | 38.2 | 9 | 160235 |
| centre | full | 4 | inset alone | 1 | - | 469.6 | 1 | - | - | - | 304.1 | 91.7 | 322.1 | - | - | 35.0 | 0.925 | 0.5 | 37.3 | 9 | 160311 |
| centre | full | 4 | inset composited | 1 | - | 469.6 | 1 | - | - | - | 304.1 | 91.7 | 322.1 | 37.1 | 0.957 | 35.2 | 0.930 | - | - | - | - |
| centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 55.1 | 0.996 | 46.0 | 0.971 | 0.0 | 0.0 | 0 | 39403 |
| centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 626.6 | 626.6 | 45.9 | - | - | 185.6 | 49.2 | 0.995 | 40.6 | 0.962 | 0.6 | 5.1 | 12 | 34587 |
| centre | crop | 3 | blocks + crop | 0-1 | 22 | 702.4 | 1 | 843.0 | 843.0 | 570.9 | - | - | 198.5 | 52.1 | 0.996 | 42.9 | 0.969 | 0.4 | 2.4 | 4 | 37884 |
| centre | crop | 4c | inset alone (crop) | 0 | - | 518.0 | 1 | - | - | - | 320.0 | 127.8 | 130.2 | - | - | 45.3 | 0.969 | 0.2 | 0.6 | 1 | 39103 |
| centre | crop | 4c | inset composited (crop) | 0 | - | 518.0 | 1 | - | - | - | 320.0 | 127.8 | 130.2 | 54.3 | 0.996 | 45.4 | 0.971 | - | - | - | - |
| off-centre | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 48.3 | 0.985 | 44.7 | 0.964 | 0.0 | 0.0 | 0 | 73250 |
| off-centre | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 808.8 | 808.8 | 111.6 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 725.7 | 725.7 | 320.8 | - | - | 1136.5 | 38.4 | 0.967 | 36.7 | 0.940 | 2.3 | 26.7 | 14 | 62776 |
| off-centre | full | 4 | inset alone | 0 | - | 2299.1 | 1 | - | - | - | 1664.7 | 697.7 | 210.5 | - | - | 43.6 | 0.959 | 0.3 | 5.1 | 1 | 72636 |
| off-centre | full | 4 | inset composited | 0 | - | 2299.1 | 1 | - | - | - | 1664.7 | 697.7 | 210.5 | 38.9 | 0.970 | 42.8 | 0.962 | - | - | - | - |
| off-centre | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 56.5 | 0.997 | 47.5 | 0.978 | 0.0 | 0.0 | 0 | 20387 |
| off-centre | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 619.6 | 619.6 | 37.7 | - | - | 131.9 | 52.0 | 0.997 | 43.1 | 0.975 | 0.7 | 6.6 | 9 | 18623 |
| off-centre | crop | 3 | blocks + crop | 0-1 | 22 | 702.4 | 1 | 832.2 | 832.2 | 396.5 | - | - | 136.0 | 53.0 | 0.997 | 43.9 | 0.976 | 0.6 | 7.0 | 6 | 19134 |
| off-centre | crop | 4c | inset alone (crop) | 0 | - | 466.6 | 1 | - | - | - | 257.3 | 95.6 | 82.2 | - | - | 46.4 | 0.975 | 0.2 | 0.8 | 1 | 20237 |
| off-centre | crop | 4c | inset composited (crop) | 0 | - | 466.6 | 1 | - | - | - | 257.3 | 95.6 | 82.2 | 55.2 | 0.997 | 46.7 | 0.978 | - | - | - | - |
| close-up | full | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 46.9 | 0.979 | 45.6 | 0.970 | 0.0 | 0.0 | 0 | 66536 |
| close-up | full | 1 | whole level | 1 | 1 | 518.0 | 1 | 758.2 | 758.2 | 71.5 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 2 | blocks | 1 | 1 | 518.0 | 1 | 675.0 | 675.0 | 144.3 | - | - | 1399.1 | 34.5 | 0.921 | 39.3 | 0.954 | 0.6 | 197.2 | 24 | 50851 |
| close-up | full | 4 | inset alone | 0 | - | 1992.6 | 1 | - | - | - | 910.5 | 278.3 | 181.0 | - | - | 44.6 | 0.967 | 0.3 | 2.8 | 4 | 64071 |
| close-up | full | 4 | inset composited | 0 | - | 1992.6 | 1 | - | - | - | 910.5 | 278.3 | 181.0 | 34.6 | 0.922 | 43.6 | 0.968 | - | - | - | - |
| close-up | crop | 0 | level 0, JPEG 95 (floor) | 0 | 1 | - | 1 | - | - | - | - | - | - | 62.1 | 0.999 | 52.6 | 0.993 | 0.0 | 0.0 | 0 | 8093 |
| close-up | crop | 1c | whole level + crop | 1 | 1 | 518.0 | 1 | 697.9 | 697.9 | 47.2 | - | - | 80.9 | 54.6 | 0.999 | 45.2 | 0.992 | 0.4 | 2.8 | 8 | 7478 |
| close-up | crop | 3 | blocks + crop | 0-1 | 24 | 719.2 | 1 | 991.5 | 991.5 | 585.8 | - | - | 82.7 | 60.0 | 0.999 | 50.5 | 0.993 | 0.2 | 1.1 | 1 | 7980 |
| close-up | crop | 4c | inset alone (crop) | 0 | - | 66.3 | 1 | - | - | - | 93.4 | 70.9 | 35.9 | - | - | 51.9 | 0.992 | 0.2 | 0.4 | 1 | 8039 |
| close-up | crop | 4c | inset composited (crop) | 0 | - | 66.3 | 1 | - | - | - | 93.4 | 70.9 | 35.9 | 61.8 | 0.999 | 52.3 | 0.992 | - | - | - | - |

