"""Reviewed embedded ELF digests and raw job registration digests. See games/spu.py."""
from launcher.profile_model import SpuProgram

DISC = (
    SpuProgram(1, "spu_0000_at_00606080", "elf", "c38f4e0fa526b9ebd6aa8be50c8533df3a6de795752538e87375c0936912d6ce"),
    SpuProgram(2, "spu_0001_at_0060B880", "elf", "974134e1b2cb35b86318063def03dcac3ccfb364f87e6965af89f8a5946a87a6"),
    SpuProgram(3, "spu_0002_at_00619D00", "elf", "1c5cf86c5a16aa81d8c8d87c3186eb53e3f28ca45f739596ea64fd3114e02a83"),
    SpuProgram(4, "spu_0003_at_006A5B00", "elf", "b80b15ab1d877e1b905ac1324e390a3631798802182eeb9d6009e1f563b7c77b"),
    SpuProgram(5, "spu_0004_at_006A6980", "elf", "0cd9b8b1e2dc9a17c8f6ef022dcdd92de648d020c3c51e5d5d8ce99ee6853dce"),
    SpuProgram(6, "spu_0005_at_006A8C80", "elf", "a4a062090f8d0a7df53a488dcf4f6d6621172f9f6730fe03349f4f7aa6afcacc"),
    SpuProgram(7, "spu_0006_at_006A9280", "elf", "dd7128d16f238e4898fc41e14e4112e51ad2800ccc284a857ed0b9f5558ff5d3"),
    SpuProgram(8, "spu_0007_at_006B3D00", "elf", "e37b947464b823e070bf5c51a672c5d192387bf727740e6b1abf3084dfe41e96"),
    SpuProgram(32, "tv_job_32", "registrations", "442e87d210d544ce24c7f46c8d670bfcdf2c31fda220eae437836f165c2b2401"),
    SpuProgram(33, "tv_job_33", "registrations", "51d0f6495316fd8324efd37755caac2ac51cada8b8efb145322fefd45eba9da6"),
    SpuProgram(34, "tv_job_34", "registrations", "0eab4027ff7b316747f6692b42d7f118dc5a14c416ae145613f58b77b62d8789"),
    SpuProgram(35, "tv_job_35", "registrations", "bf41e1fc3a3bb0f953763a249827a8fadd8ff03426b5ce6eca28bba2ca71387d"),
    SpuProgram(36, "tv_job_36", "registrations", "012db1003c865a5d4a5271888396511e2491e7256ecef9808c32630f92dcf102"),
    SpuProgram(37, "tv_job_37", "registrations", "bb03956988e0665d0e19855f47e0e69137b0378010ee58c52d441bbe367d71ab"),
    SpuProgram(38, "tv_signal", "registrations", "523b8a20a0a82e4ff492f3f89d6b1de8c8e0715a8c68eab19babb2885acabe7d"),
    SpuProgram(39, "tv_job_39", "registrations", "e41ff1b329c5a2ddbf7584619189c3431c90d5050337c0daeea5757085075a2b"),
    SpuProgram(40, "tv_job_40", "registrations", "301f9122f83b6e4b15c184e89ea59780ff255562f2695cc00ec2077730e2f8b2"),
    SpuProgram(41, "tv_job_41", "registrations", "c27b1dc884a819de66275e4d39f2e68cc43cfdf8d79889341939f4d938bf396d"),
    SpuProgram(42, "tv_job_42", "registrations", "b585f3d2e752123b314f129c8eea10f0fed09293f095160324d110640c655653"),
    SpuProgram(43, "tv_job_43", "registrations", "fbf325b32b92b423e56c12c88d9ac93c76f7413668cea6a4e705676a912ab521"),
    SpuProgram(44, "tv_job_44", "registrations", "d12823c262396b9d5f21fdff44a66a1d1b811614cdcad5e2afabf15c010a02cf"),
)
