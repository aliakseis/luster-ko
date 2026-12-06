"""Test script for Luster-KO's Literal / Enum parameter controls.

Load this file in Luster-KO's Python scripting UI. It exposes four image
operations. Each operation should show the annotated parameter as a QComboBox.

The functions intentionally return an image unchanged or resized so they can
be tested without additional packages beyond NumPy and OpenCV, which Luster-KO
already uses in its image scripts.
"""

from __future__ import annotations

from enum import Enum
from typing import Literal, Optional

import cv2
import numpy as np


class Interpolation(Enum):
    NEAREST = cv2.INTER_NEAREST
    BILINEAR = cv2.INTER_LINEAR
    BICUBIC = cv2.INTER_CUBIC


def test_literal_interpolation(
    image: np.ndarray,
    interpolation: Literal["nearest", "bilinear", "bicubic"] = "bilinear",
    scale: float = 1.0,
) -> np.ndarray:
    """Test a plain Literal dropdown.

    Args:
        image: Input image.
        interpolation: Select nearest, bilinear, or bicubic interpolation.
        scale: Output scale; 1.0 keeps the original dimensions.

    Returns:
        Resized image.
    """
    methods = {
        "nearest": cv2.INTER_NEAREST,
        "bilinear": cv2.INTER_LINEAR,
        "bicubic": cv2.INTER_CUBIC,
    }
    height, width = image.shape[:2]
    new_size = (max(1, round(width * scale)), max(1, round(height * scale)))
    return cv2.resize(image, new_size, interpolation=methods[interpolation])


def test_optional_literal(
    image: np.ndarray,
    interpolation: Optional[Literal["nearest", "bilinear", "bicubic"]] = None,
) -> np.ndarray:
    """Test Optional[Literal] and the explicit None dropdown entry.

    Args:
        image: Input image.
        interpolation: None keeps the image unchanged; otherwise resize it
            to the same dimensions using the selected interpolation method.

    Returns:
        Input image, or a same-size resized image.
    """
    if interpolation is None:
        return image.copy()

    methods = {
        "nearest": cv2.INTER_NEAREST,
        "bilinear": cv2.INTER_LINEAR,
        "bicubic": cv2.INTER_CUBIC,
    }
    height, width = image.shape[:2]
    return cv2.resize(image, (width, height), interpolation=methods[interpolation])


def test_enum_interpolation(
    image: np.ndarray,
    interpolation: Interpolation = Interpolation.BILINEAR,
) -> np.ndarray:
    """Test Enum dropdown; the UI should show member names.

    Args:
        image: Input image.
        interpolation: Enum member selecting the interpolation algorithm.

    Returns:
        Resized image.
    """
    height, width = image.shape[:2]
    return cv2.resize(image, (width, height), interpolation=interpolation.value)


def test_optional_enum_interpolation(
    image: np.ndarray,
    interpolation: Optional[Interpolation] = None,
) -> np.ndarray:
    """Test Optional[Enum], including conversion of the None entry.

    Args:
        image: Input image.
        interpolation: None returns an unchanged copy; otherwise uses the
            selected Enum member.

    Returns:
        Input image copy or same-size resized image.
    """
    if interpolation is None:
        return image.copy()

    height, width = image.shape[:2]
    return cv2.resize(image, (width, height), interpolation=interpolation.value)
