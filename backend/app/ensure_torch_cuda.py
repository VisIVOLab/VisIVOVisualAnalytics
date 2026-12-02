"""Install a CUDA-enabled PyTorch build when an NVIDIA GPU is available."""

from __future__ import annotations

import platform
import re
import subprocess
import sys

_CUDA_WHEELS = (
    ((12, 6), "cu126"),
    ((12, 4), "cu124"),
    ((12, 1), "cu121"),
    ((11, 8), "cu118"),
)


def cuda_wheel_index(driver_cuda: str) -> str | None:
    """Return the newest supported PyTorch wheel index compatible with the driver."""
    match = re.fullmatch(r"(\d+)\.(\d+)", driver_cuda.strip())
    if match is None:
        return None

    driver_version = (int(match.group(1)), int(match.group(2)))
    for minimum, index in _CUDA_WHEELS:
        if driver_version >= minimum:
            return index
    return None


def _nvidia_smi_output() -> str | None:
    try:
        result = subprocess.run(
            ["nvidia-smi"],
            capture_output=True,
            text=True,
            timeout=10,
            check=False,
        )
    except FileNotFoundError:
        print("[cuda-setup] nvidia-smi not found; keeping the default PyTorch build.")
        return None
    except subprocess.TimeoutExpired:
        print("[cuda-setup] nvidia-smi timed out; keeping the default PyTorch build.")
        return None

    if result.returncode != 0:
        print("[cuda-setup] nvidia-smi could not query a GPU; keeping the default PyTorch build.")
        return None
    return result.stdout


def ensure_cuda_torch() -> int:
    if platform.system() not in {"Windows", "Linux"}:
        print("[cuda-setup] CUDA PyTorch wheels are not used on this platform.")
        return 0

    output = _nvidia_smi_output()
    if output is None:
        return 0

    match = re.search(r"CUDA Version:\s*(\d+\.\d+)", output)
    if match is None:
        print("[cuda-setup] GPU found, but nvidia-smi reported no CUDA driver version.")
        return 1

    import torch

    if torch.version.cuda is not None:
        if torch.cuda.is_available():
            print(
                f"[cuda-setup] CUDA PyTorch {torch.version.cuda} is ready "
                f"({torch.cuda.get_device_name(0)})."
            )
            return 0
        print(
            f"[cuda-setup] PyTorch has CUDA {torch.version.cuda}, but CUDA is "
            "unavailable to this process; leaving the installed build unchanged."
        )
        return 1

    index = cuda_wheel_index(match.group(1))
    if index is None:
        print(
            f"[cuda-setup] Driver CUDA {match.group(1)} is too old for the "
            "supported PyTorch CUDA wheels; keeping the CPU build."
        )
        return 1

    index_url = f"https://download.pytorch.org/whl/{index}"
    print(
        f"[cuda-setup] NVIDIA GPU found; installing PyTorch from {index_url} "
        "(this may take several minutes).",
        flush=True,
    )
    subprocess.run(
        [
            sys.executable,
            "-m",
            "pip",
            "install",
            "--force-reinstall",
            "--progress-bar",
            "raw",
            "torch",
            "--index-url",
            index_url,
        ],
        check=True,
    )

    verification = subprocess.run(
        [
            sys.executable,
            "-c",
            "import torch; print(torch.version.cuda or ''); "
            "print(int(torch.cuda.is_available()))",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    if verification.returncode != 0:
        print(verification.stderr.strip())
        return 1

    lines = verification.stdout.strip().splitlines()
    if len(lines) < 2 or not lines[0] or lines[1] != "1":
        print(
            "[cuda-setup] The CUDA PyTorch install completed, but CUDA verification "
            "failed. See the startup log for details."
        )
        return 1

    print(f"[cuda-setup] CUDA PyTorch {lines[0]} is ready.")
    return 0


if __name__ == "__main__":
    raise SystemExit(ensure_cuda_torch())
