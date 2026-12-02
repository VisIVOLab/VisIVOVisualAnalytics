from app.ensure_torch_cuda import cuda_wheel_index


def test_cuda_wheel_index_uses_highest_compatible_build():
    assert cuda_wheel_index("12.6") == "cu126"
    assert cuda_wheel_index("12.5") == "cu124"
    assert cuda_wheel_index("12.1") == "cu121"
    assert cuda_wheel_index("11.8") == "cu118"


def test_cuda_wheel_index_rejects_unrecognized_or_unsupported_versions():
    assert cuda_wheel_index("11.7") is None
    assert cuda_wheel_index("not-a-version") is None
