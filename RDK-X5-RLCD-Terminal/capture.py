"""Single native MIPI capture on RDK X5, after auto-exposure settles."""
import sys
import cv2
import numpy as np
from hobot_vio import libsrcampy


def capture(path, width=1920, height=1080):
    cam = libsrcampy.Camera()
    if cam.open_cam(0, -1, 30, width, height):
        raise RuntimeError("MIPI camera open failed")
    try:
        for _ in range(36):
            frame = cam.get_img(1)
        raw = np.frombuffer(frame, np.uint8).reshape(height*3//2, width)
        bgr = cv2.cvtColor(raw, cv2.COLOR_YUV2BGR_NV12)
        if not cv2.imwrite(path, bgr, [cv2.IMWRITE_JPEG_QUALITY, 97]):
            raise OSError(path)
        print("Saved", path, width, height)
    finally:
        cam.close_cam()


if __name__ == "__main__":
    capture(sys.argv[1], *map(int, sys.argv[2:]))
