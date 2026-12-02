#import os
import torch
import numpy as np
from .state import load_model_state_dict
from .cosmology import dis
from .displacement import pos2dis, dis2pos
#from pathlib import Path
#from astropy.io import fits

from .srsgan2 import *
import torch
import math
import psutil
import gc

class SuperResolution:
    def __init__(self):
        self.model = None
        self.m0 = None
        self.k = None
        self.device = "cpu" if not torch.cuda.is_available() else "cuda"

    def calibrate_3d_formula(
        self,
        in_chan: int,
        min_side: int = 8,
        dtype=torch.float32,
        max_vram_fraction: float = 0.75
    ): 
        assert self.device == "cuda" #TODO: implement also for cpu
        self.model = self.model.to(self.device).to(dtype).eval()

        with torch.no_grad():
            w = torch.randn(1, in_chan, min_side, min_side, min_side, device=self.device, dtype=dtype)
            _ = self.model(w)
            del w
        torch.cuda.synchronize()
        
        candidate_sides = [s for s in [8, 10, 12, 16, 20, 24, 28, 32, 40, 48] if s >= min_side]
        
        _, total_vram = torch.cuda.mem_get_info(self.device)
        vram_stop_threshold = total_vram * max_vram_fraction
        
        voxels_list = []
        peaks_list = []
        
        for side in candidate_sides:
            torch.cuda.empty_cache()
            torch.cuda.reset_peak_memory_stats(self.device)
            
            try:
                dummy_vol = torch.randn(1, in_chan, side, side, side, device=self.device, dtype=dtype)
                with torch.no_grad():
                    out = self.model(dummy_vol)
                    del out
                del dummy_vol
                torch.cuda.synchronize()
                
                peak_bytes = torch.cuda.max_memory_reserved(self.device)
                voxels_list.append(side ** 3)
                peaks_list.append(peak_bytes)
                
                if len(voxels_list) >= 2 and peak_bytes >= vram_stop_threshold: # canditates found
                    break
                    
            except RuntimeError as e:
                if "out of memory" in str(e).lower():
                    # cleanup
                    gc.collect()
                    torch.cuda.empty_cache()
                    break
                raise e

        if len(voxels_list) < 2:
            raise RuntimeError(
                f"GPU VRAM is insufficient for the smallest test sides ({candidate_sides[:2]})."
            )

        v1, v2 = voxels_list[-2], voxels_list[-1]
        p1, p2 = peaks_list[-2], peaks_list[-1]
        
        k = (p2 - p1) / (v2 - v1)
        m0 = max(0.0, p2 - (k * v2))
        
        return m0, k


    def predict_max_num_voxel_cube(self, Ng, upsample_fac, margin: float = 1.25, multiple_of: int = 1) -> int:
        if self.device == "cuda":
            torch.cuda.empty_cache()
            free_driver_bytes, _ = torch.cuda.mem_get_info(0)
            pytorch_reserved_bytes = torch.cuda.memory_reserved(0)
            
            total_available_bytes = free_driver_bytes + pytorch_reserved_bytes
            usable_bytes = (total_available_bytes / margin) - self.m0
            
            if usable_bytes <= 0 or self.k <= 0:
                return 0
                
            raw_side = (usable_bytes / self.k) ** (1 / 3)
            safe_side = int(math.floor(raw_side / multiple_of)) * multiple_of
            return max(0, safe_side)
        
        elif self.device == "cpu":
            required_bytes = 4 * Ng**3 * 3 #NOTE: hardcoded for 3 channels
            available_bytes = psutil.virtual_memory().available / margin
            raw_side = (min(required_bytes, available_bytes)/(4*3)) ** (1/3) #NOTE: hardcoded for 3 channels
            safe_side = int(math.floor(raw_side / multiple_of)) * multiple_of
            return max(0, safe_side)





    def load_model(self, weights_path: str):
        model = G(3,3,2) # NOTE: hardcoded for now
        state = torch.load(weights_path, map_location=self.device)
        load_model_state_dict(model, state['model'])
        model.to(self.device)
        model.eval()

        self.model = model

        if self.device == "cuda":
            self.m0, self.k = self.calibrate_3d_formula(3) #NOTE: hardcoded for 3 channels
  

    def clear_inference_cache(self):
        gc.collect()
        if torch.cuda.is_available():
            torch.cuda.empty_cache()

    @torch.inference_mode()
    def run_on_fits(self, arr: np.ndarray, scale: int):
        arr = np.asarray(arr, dtype=np.float32)
        x = torch.from_numpy(arr).unsqueeze(0).unsqueeze(0).to(self.device)  # [1,1,H,W]
        y = self.model(x)
        out = y.detach().cpu().numpy()[0, 0]
        return out.astype(np.float32)

    @torch.inference_mode()
    def _run_on_nbody(self, arr: np.ndarray, boxsize, Ng, upsample_fac: int = 2, kind: str = None, pad=2, cosmology: str = None, particle_mass: float = None, sr_history: int = 0, padding_mode: str ="clip", logger=None):
        #NOTE: boxsize and Ng must be the original full volume values
        if upsample_fac != 2:
            raise NotImplementedError

        safe_side = None #TODO:it may be needed to use a safe_side always smaller or equal to the shortest dimension of arr to prevent artifacts in non cubic arrs

        arr = arr.squeeze(0).transpose(1,2,3,0)

        super_resolved = np.zeros((1, 3, arr.shape[0] * upsample_fac, arr.shape[1] * upsample_fac, arr.shape[2] * upsample_fac)) #NOTE: hardcoded for 3 channels
        step_side = self.safe_side - pad*2
        crop_boxsize = boxsize * self.safe_side/(Ng*(2**sr_history))

        for ix in range(int((arr.shape[0] + step_side-1)/step_side)):
            for iy in range(int((arr.shape[1] + step_side-1)/step_side)):
                for iz in range(int((arr.shape[2] + step_side-1)/step_side)):
                    sx, sy, sz = ix * step_side, iy * step_side, iz * step_side

                    #unpadded_shape = (
                    #    min(sx + step_side, arr.shape[0]) - sx,
                    #    min(sy + step_side, arr.shape[1]) - sy,
                    #    min(sz + step_side, arr.shape[2]) - sz,
                    #)

                    idx_x = np.arange(sx - pad, sx + step_side + pad)
                    idx_y = np.arange(sy - pad, sy + step_side + pad)
                    idx_z = np.arange(sz - pad, sz + step_side + pad)

                    x = (
                        arr.take(idx_x, axis=0, mode=padding_mode)
                        .take(idx_y, axis=1, mode=padding_mode)
                        .take(idx_z, axis=2, mode=padding_mode)
                    )

                    
                    logger.info("[vbt-sr] x shape after crop: %s", str(x.shape))

                    x = pos2dis(x, boxsize * self.safe_side/(Ng*(2**sr_history)), self.safe_side) #TODO:use LR version of pos2dis if needed
                    dis(x)
                    x = x.transpose(3, 0, 1, 2)
                    x = np.expand_dims(x, axis=0)
                    x = torch.from_numpy(np.array(x, dtype=np.float32, copy=True)).to(self.device)
                    logger.info("[vbt-sr] x shape before inference: %s", str(x.shape))
                    y = self.model(x).detach().cpu().numpy() #from (step_side + 2*2) to 2*(step_side + 2*2-3)=2*step_side+2 NOTE:hardcoded for x2 upsample
                    y = y.squeeze(0)
                    y = y[:, 1:-1, 1:-1, 1:-1]
                    dis(y, undo=True)
                    logger.info("[vbt-sr] y shape after inference: %s, %s", str(y.shape), str(upsample_fac*step_side))
                    y = dis2pos(y, boxsize * step_side/(Ng*(2**sr_history)), upsample_fac*step_side) 

                    y[0, :, :, :] += ix*crop_boxsize
                    y[1, :, :, :] += iy*crop_boxsize
                    y[2, :, :, :] += iz*crop_boxsize

                    
                    coords = [ix, iy, iz]
                    dst_slices = [slice(None), slice(None)]
                    src_slices = [slice(None)]

                    for axis, coord in enumerate(coords):
                        start = coord * upsample_fac
                        end = min((coord + step_side) * upsample_fac, arr.shape[axis])
                        
                        length = min(end - start, y.shape[axis + 1])
                        
                        dst_slices.append(slice(start, start + length))
                        src_slices.append(slice(0, length))

                    super_resolved[tuple(dst_slices)] = y[tuple(src_slices)]
        
        return super_resolved


    @torch.inference_mode()
    def run_on_nbody(
        self, arr: np.ndarray, boxsize, Ng, upsample_fac: int = 2, 
        kind: str = None, pad: int = 2, cosmology: str = None, 
        particle_mass: float = None, sr_history: int = 0, 
        padding_mode: str = "wrap", logger=None
    ):
        if upsample_fac != 2:
            raise NotImplementedError

        # Ensure array is (Nx, Ny, Nz, 3)
        arr = arr.squeeze(0).transpose(1, 2, 3, 0)
        nx, ny, nz, _ = arr.shape

        super_resolved = np.zeros(
            (1, 3, nx * upsample_fac, ny * upsample_fac, nz * upsample_fac),
            dtype=np.float32
        )

        safe_side = self.predict_max_num_voxel_cube(Ng, upsample_fac, margin=1.2 if self.device == "cuda" else 4) #doesn't work for cpu yet (throws error here or in the next lines)
        logger.info("[vbt] super-resolution safe side: %s", str(safe_side))
        step_side = safe_side - pad * 2
        
        # Physical size of one LR grid cell and the cropped input volume
        current_Ng = Ng * (2 ** sr_history)
        lr_cellsize = boxsize / current_Ng
        crop_boxsize = lr_cellsize * safe_side
        valid_boxsize = lr_cellsize * step_side

        for ix in range((nx + step_side - 1) // step_side):
            for iy in range((ny + step_side - 1) // step_side):
                for iz in range((nz + step_side - 1) // step_side):
                    sx, sy, sz = ix * step_side, iy * step_side, iz * step_side

                    idx_x = np.arange(sx - pad, sx + step_side + pad)
                    idx_y = np.arange(sy - pad, sy + step_side + pad)
                    idx_z = np.arange(sz - pad, sz + step_side + pad)

                    x = (
                        arr.take(idx_x, axis=0, mode=padding_mode)
                        .take(idx_y, axis=1, mode=padding_mode)
                        .take(idx_z, axis=2, mode=padding_mode)
                    ).copy()

                    # 1. Shift global positions so the padded crop's corner aligns with (0,0,0)
                    x[..., 0] -= (sx - pad) * lr_cellsize
                    x[..., 1] -= (sy - pad) * lr_cellsize
                    x[..., 2] -= (sz - pad) * lr_cellsize
                    
                    # Wrap across full boxsize to handle periodic boundary crops cleanly
                    x -= np.rint(x / boxsize) * boxsize

                    # 2. Convert to displacement field
                    x = pos2dis(x, crop_boxsize, safe_side)
                    dis(x)

                    # 3. Model inference
                    x = torch.from_numpy(x.transpose(3, 0, 1, 2)).unsqueeze(0).float().to(self.device)
                    y = self.model(x).detach().cpu().numpy().squeeze(0)
                    
                    # Trim the remaining 1-cell HR border (since pad=2 -> 2*2 - 3 = 1)
                    y = y[:, 1:-1, 1:-1, 1:-1]
                    dis(y, undo=True)

                    # 4. Convert back to positions WITHOUT local crop wrapping
                    y = dis2pos(y, valid_boxsize, upsample_fac * step_side, wrap=False)

                    # Shift back to global coordinates using the unpadded tile start (sx, sy, sz)
                    y[0] += sx * lr_cellsize
                    y[1] += sy * lr_cellsize
                    y[2] += sz * lr_cellsize

                    # Wrap against the FULL simulation boxsize
                    y %= boxsize

                    # 5. Stitch into output using particle start indices (sx, sy, sz)
                    starts = [sx, sy, sz]
                    dst_slices = [slice(None), slice(None)]
                    src_slices = [slice(None)]

                    for axis, s_idx in enumerate(starts):
                        hr_start = s_idx * upsample_fac
                        hr_end = min((s_idx + step_side) * upsample_fac, arr.shape[axis] * upsample_fac)
                        length = hr_end - hr_start

                        dst_slices.append(slice(hr_start, hr_end))
                        src_slices.append(slice(0, length))

                    super_resolved[tuple(dst_slices)] = y[tuple(src_slices)]

        return super_resolved
