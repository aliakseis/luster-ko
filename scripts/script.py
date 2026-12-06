import cv2
import numpy as np
from PIL import Image
from skimage.segmentation import slic, find_boundaries
from skimage.util import img_as_ubyte

def denoise_image(image: np.ndarray, strength: int = 10) -> np.ndarray:
    """Applies denoising to an image using OpenCV's fastNlMeansDenoisingColored.

    Args:
        image (np.ndarray): Input image as a NumPy array (should be BGR).
        strength (int, optional): Denoising strength. Defaults to 10.

    Returns:
        np.ndarray: Denoised image.
    """
    return cv2.fastNlMeansDenoisingColored(image, None, strength, strength, 7, 21)

def blur_image(image: np.ndarray, kernel_size: int = 5) -> np.ndarray:
    """Applies filtering for basic image blurring, preserving color.

    Args:
        image (np.ndarray): Input blurry image as a NumPy array (should be BGR).
        kernel_size (int, optional): Size of the blur kernel. Defaults to 5.

    Returns:
        np.ndarray: Deblurred image.
    """
    kernel = np.ones((kernel_size, kernel_size), np.float32) / (kernel_size ** 2)
    
    # Apply the filter to each color channel separately to preserve color.
    channels = cv2.split(image)
    blurred_channels = [cv2.filter2D(channel, -1, kernel) for channel in channels]
    
    # Merge channels back
    return cv2.merge(blurred_channels)

def deblur_image(image: np.ndarray, kernel_size: int = 5) -> np.ndarray:
    """Applies Wiener filtering for image deblurring while preserving colors.

    Args:
        image (np.ndarray): Blurry image (BGR format).
        kernel_size (int, optional): Size of the blur kernel. Defaults to 5.

    Returns:
        np.ndarray: Deblurred image.
    """
    # Convert image to float32 for better accuracy
    image = np.float32(image) / 255.0

    # Apply Wiener filter to each channel separately
    channels = cv2.split(image)
    deblurred_channels = [cv2.GaussianBlur(channel, (kernel_size, kernel_size), 0) for channel in channels]

    # Boost the original image by subtracting the blurred version
    sharpened_channels = [cv2.addWeighted(orig, 1.5, blur, -0.5, 0) for orig, blur in zip(channels, deblurred_channels)]

    # Merge channels back and convert to uint8
    deblurred_image = cv2.merge(sharpened_channels)
    deblurred_image = np.clip(deblurred_image * 255, 0, 255).astype(np.uint8)

    return deblurred_image

def gamma_correct(image: np.ndarray, gamma: float = 1.2) -> np.ndarray:
    """Adjusts image brightness using gamma correction.

    Args:
        image (np.ndarray): Input image as a NumPy array (should be BGR).
        gamma (float, optional): Gamma correction factor. Defaults to 1.2.

    Returns:
        np.ndarray: Gamma-adjusted image.
    """
    inv_gamma = 1.0 / gamma
    lookup_table = np.array([((i / 255.0) ** inv_gamma) * 255 for i in range(256)]).astype("uint8")
    
    # Apply gamma correction to all channels
    return cv2.LUT(image, lookup_table)

def enhance_contrast(image: np.ndarray, clip_limit: float = 2.0, tile_grid_width: int = 8, tile_grid_height: int = 8) -> np.ndarray:
    """Enhances contrast of a color image using CLAHE applied to the L channel in LAB space.

    Args:
        image (np.ndarray): Input color image (BGR format).
        clip_limit (float, optional): Threshold for contrast clipping. Defaults to 2.0.
        tile_grid_width (int, optional): Width of the grid for local histogram equalization. Defaults to 8.
        tile_grid_height (int, optional): Height of the grid for local histogram equalization. Defaults to 8.

    Returns:
        np.ndarray: Contrast-enhanced image.
    """
    # Convert to LAB color space
    lab = cv2.cvtColor(image, cv2.COLOR_BGR2LAB)
    
    # Apply CLAHE only to the L channel
    l, a, b = cv2.split(lab)
    clahe = cv2.createCLAHE(clipLimit=clip_limit, tileGridSize=(tile_grid_width, tile_grid_height))
    l = clahe.apply(l)

    # Merge channels back and convert to BGR
    enhanced_lab = cv2.merge([l, a, b])
    enhanced_image = cv2.cvtColor(enhanced_lab, cv2.COLOR_LAB2BGR)

    return enhanced_image

def resize_image(image: np.ndarray, width: int = 320, height: int = 320) -> np.ndarray:
    """Resizes an image to the specified width and height.

    Args:
        image (np.ndarray): Input image as a NumPy array.
        width (int): Target width in pixels.
        height (int): Target height in pixels.

    Returns:
        np.ndarray: Resized image.
    """
    return cv2.resize(image, (width, height), interpolation=cv2.INTER_LINEAR)

def extract_fragment(image: np.ndarray, x: int, y: int, width: int, height: int) -> np.ndarray:
    """Extracts a rectangular fragment from an image.

    Args:
        image (np.ndarray): Input image as a NumPy array (BGR or grayscale).
        x (int): Left coordinate of the fragment.
        y (int): Top coordinate of the fragment.
        width (int): Width of the fragment.
        height (int): Height of the fragment.

    Returns:
        np.ndarray: Extracted image fragment.

    Raises:
        ValueError: If the requested fragment is out of image bounds.
    """
    h, w = image.shape[:2]

    # Validate bounds
    if x < 0 or y < 0 or x + width > w or y + height > h:
        raise ValueError("Requested fragment is out of image bounds.")

    return image[y:y + height, x:x + width]

def generate_mandelbrot(width: int = 800, height: int = 800, max_iter: int = 100) -> np.ndarray:
    """Generates a Mandelbrot fractal image.

    Args:
        width (int): Width of the output image.
        height (int): Height of the output image.
        max_iter (int): Maximum iterations to determine divergence.

    Returns:
        np.ndarray: Grayscale Mandelbrot fractal.
    """
    x_min, x_max, y_min, y_max = -2.0, 1.0, -1.5, 1.5
    x, y = np.linspace(x_min, x_max, width), np.linspace(y_min, y_max, height)
    X, Y = np.meshgrid(x, y)
    C = X + 1j * Y
    Z = np.zeros_like(C, dtype=np.complex128)

    mandelbrot = np.zeros(C.shape, dtype=np.uint8)

    for i in range(max_iter):
        mask = np.abs(Z) < 2
        Z[mask] = Z[mask]**2 + C[mask]
        mandelbrot[mask] = (i * 255) // max_iter
    
    return cv2.applyColorMap(mandelbrot, cv2.COLORMAP_INFERNO)

def generate_julia(width: int = 800, height: int = 800, max_iter: int = 100, c: complex = -0.7 + 0.27015j) -> np.ndarray:
    """Generates a Julia fractal image.

    Args:
        width (int): Width of the output image.
        height (int): Height of the output image.
        max_iter (int): Maximum iterations to determine divergence.
        c (complex): Complex constant for Julia set transformation.

    Returns:
        np.ndarray: Grayscale Julia fractal.
    """
    x_min, x_max, y_min, y_max = -1.5, 1.5, -1.5, 1.5
    x, y = np.linspace(x_min, x_max, width), np.linspace(y_min, y_max, height)
    X, Y = np.meshgrid(x, y)
    Z = X + 1j * Y

    julia = np.zeros(Z.shape, dtype=np.uint8)

    for i in range(max_iter):
        mask = np.abs(Z) < 2
        Z[mask] = Z[mask]**2 + c
        julia[mask] = (i * 255) // max_iter
    
    return cv2.applyColorMap(julia, cv2.COLORMAP_MAGMA)

def generate_plasma(width: int = 800, height: int = 800) -> np.ndarray:
    """Generates a plasma-like color texture.

    Args:
        width (int): Width of the output image.
        height (int): Height of the output image.

    Returns:
        np.ndarray: Colorized plasma effect.
    """
    x = np.linspace(-3, 3, width)
    y = np.linspace(-3, 3, height)
    X, Y = np.meshgrid(x, y)
    Z = np.sin(X * 3) + np.cos(Y * 3)

    plasma = cv2.normalize(Z, None, 0, 255, cv2.NORM_MINMAX).astype(np.uint8)
    return cv2.applyColorMap(plasma, cv2.COLORMAP_TWILIGHT)

def superpixel_contours(image:np.ndarray, n_segments: int=200, compactness: float=10.0):
    """
    Generate black superpixel contours on white background.
    Works for grayscale or RGB images.

    Returns: uint8 monochrome image (0 = black contour, 255 = white)
    """
    # Ensure float image for SLIC
    img_float = image.astype(np.float32) / 255.0

    # Compute superpixels
    labels = slic(img_float, n_segments=n_segments, compactness=compactness, start_label=0)

    # Find boundaries between superpixels
    boundaries = find_boundaries(labels, mode='outer')

    # Create white background
    out = np.full(boundaries.shape, 255, dtype=np.uint8)

    # Draw black contours
    out[boundaries] = 0

    return out

def superpixel_contours_cv(image: np.ndarray, n_segments: int = 200, compactness: float = 10.0) -> np.ndarray:
    """
    Generate black superpixel contours on white background using base OpenCV.
    Works for grayscale, RGB, or RGBA images of any dtype.
    """
    h, w = image.shape[:2]
    num_pixels = h * w

    # 1. Ensure K is valid (1 <= K <= num_pixels)
    k = int(max(1, min(n_segments, num_pixels)))

    # 2. Normalize image dtype to uint8 before color conversion
    if image.dtype != np.uint8:
        if np.issubdtype(image.dtype, np.floating) and image.max() <= 1.0:
            img_u8 = (image * 255).astype(np.uint8)
        else:
            img_u8 = np.clip(image, 0, 255).astype(np.uint8)
    else:
        img_u8 = image

    # 3. Ensure strictly 3 channels (handles Grayscale and RGBA)
    if img_u8.ndim == 2:
        img_3ch = cv2.cvtColor(img_u8, cv2.COLOR_GRAY2RGB)
    elif img_u8.shape[2] == 4:
        img_3ch = cv2.cvtColor(img_u8, cv2.COLOR_RGBA2RGB)
    else:
        img_3ch = img_u8[:, :, :3]

    img_lab = cv2.cvtColor(img_3ch, cv2.COLOR_RGB2Lab).astype(np.float32)

    # 4. Build 5D feature vectors and force strict float32 (CV_32F)
    grid_y, grid_x = np.mgrid[0:h, 0:w]
    step = np.sqrt(num_pixels / k)
    spatial_weight = np.float32(compactness / step)

    features = np.empty((num_pixels, 5), dtype=np.float32)
    features[:, :3] = img_lab.reshape(-1, 3)
    features[:, 3] = grid_x.ravel() * spatial_weight
    features[:, 4] = grid_y.ravel() * spatial_weight

    # 5. Cluster with built-in OpenCV K-Means
    criteria = (cv2.TERM_CRITERIA_EPS + cv2.TERM_CRITERIA_MAX_ITER, 10, 1.0)
    _, labels, _ = cv2.kmeans(features, k, None, criteria, 1, cv2.KMEANS_PP_CENTERS)
    labels = labels.reshape(h, w)

    # 6. Find boundaries via pixel neighbor shifts
    boundaries = np.zeros((h, w), dtype=bool)
    boundaries[:-1, :] |= (labels[:-1, :] != labels[1:, :])
    boundaries[:, :-1] |= (labels[:, :-1] != labels[:, 1:])

    out = np.full((h, w), 255, dtype=np.uint8)
    out[boundaries] = 0
    return out


def inpaint_image(img: np.ndarray,
                  mask: np.ndarray,
                  radius: int = 3,
                  method_is_telea: bool = True) -> np.ndarray:
    """
    Inpaints an image using cv2.inpaint with optional mask interval normalization.

    normalize_mask=True:
        - If mask has arbitrary range, it is normalized to [0, 255].
        - Then converted to binary {0, 255} because cv2.inpaint requires binary mask.
    """
    method = cv2.INPAINT_TELEA if method_is_telea else cv2.INPAINT_NS

    # Ensure single-channel mask
    if mask.ndim == 3:
        mask = cv2.cvtColor(mask, cv2.COLOR_BGR2GRAY)

    mask = mask.astype(np.float32)

    m_min = mask.min()
    m_max = mask.max()


    # Convert to binary mask required by OpenCV
    mask = (mask < ((m_min + m_max) / 2)).astype(np.uint8) * 255

    return cv2.inpaint(img, mask, radius, method)

def object_contour(
    selection: tuple,
    image: np.ndarray,
    markup: np.ndarray,
    thickness: int = 2
) -> np.ndarray:
    """Extracts an object contour using GrabCut and draws it onto the markup layer.

    Args:
        selection (tuple): Selection rectangle (x, y, width, height) in image coordinates.
        image (np.ndarray): Full input image, RGB or RGBA.
        markup (np.ndarray): Existing grayscale markup layer.
        thickness (int): Contour line thickness in pixels (-1 fills the entire object).

    Returns:
        np.ndarray: Updated grayscale markup layer with the object contour added.
    """
    if image is None or image.size == 0:
        if markup is not None and markup.size > 0:
            return np.ascontiguousarray(markup, dtype=np.uint8)
        return np.zeros((1, 1), dtype=np.uint8)

    img_h, img_w = image.shape[:2]

    # Ensure we have a contiguous 2D uint8 grayscale array for OpenCV.
    if markup is None or markup.size == 0:
        result_markup = np.zeros((img_h, img_w), dtype=np.uint8)
    else:
        base_markup = markup[:, :, 0] if markup.ndim == 3 else markup
        result_markup = np.ascontiguousarray(base_markup, dtype=np.uint8).copy()

    if selection is None:
        return result_markup

    x, y, w, h = map(int, selection)

    # Clip selection to image boundaries.
    x0 = max(0, x)
    y0 = max(0, y)
    x1 = min(img_w, x + w)
    y1 = min(img_h, y + h)

    w = x1 - x0
    h = y1 - y0

    if w < 3 or h < 3:
        return result_markup

    # GrabCut requires a contiguous 3-channel BGR image.
    if image.ndim == 2:
        bgr = cv2.cvtColor(np.ascontiguousarray(image), cv2.COLOR_GRAY2BGR)
    else:
        rgb = np.ascontiguousarray(image[:, :, :3])
        bgr = cv2.cvtColor(rgb, cv2.COLOR_RGB2BGR)

    # Initialize the GrabCut mask.
    mask = np.full((img_h, img_w), cv2.GC_BGD, dtype=np.uint8)

    # Everything inside the selection is initially probable foreground.
    mask[y0:y1, x0:x1] = cv2.GC_PR_FGD

    # A thin border inside the selection is treated as background.
    border = max(1, min(w, h) // 20)

    if w > border * 2 and h > border * 2:
        mask[y0:y0 + border, x0:x1] = cv2.GC_BGD
        mask[y1 - border:y1, x0:x1] = cv2.GC_BGD
        mask[y0:y1, x0:x0 + border] = cv2.GC_BGD
        mask[y0:y1, x1 - border:x1] = cv2.GC_BGD

    # Mark a central region as definite foreground to help initialization.
    core_margin_x = max(border + 1, w // 5)
    core_margin_y = max(border + 1, h // 5)

    cx0 = min(x1 - 1, x0 + core_margin_x)
    cy0 = min(y1 - 1, y0 + core_margin_y)
    cx1 = max(cx0 + 1, x1 - core_margin_x)
    cy1 = max(cy0 + 1, y1 - core_margin_y)

    if cx1 > cx0 and cy1 > cy0:
        mask[cy0:cy1, cx0:cx1] = cv2.GC_FGD

    # Run GrabCut.
    bg_model = np.zeros((1, 65), dtype=np.float64)
    fg_model = np.zeros((1, 65), dtype=np.float64)

    try:
        cv2.grabCut(
            bgr,
            mask,
            None,
            bg_model,
            fg_model,
            5,
            cv2.GC_INIT_WITH_MASK
        )
    except cv2.error:
        return result_markup

    # Extract the foreground mask.
    foreground = np.where(
        (mask == cv2.GC_FGD) | (mask == cv2.GC_PR_FGD),
        255,
        0
    ).astype(np.uint8)

    # Restrict foreground to the selected area.
    roi_mask = np.zeros_like(foreground)
    roi_mask[y0:y1, x0:x1] = 255
    foreground = cv2.bitwise_and(foreground, roi_mask)

    # Extract external contours.
    contours, _ = cv2.findContours(
        foreground,
        cv2.RETR_EXTERNAL,
        cv2.CHAIN_APPROX_NONE
    )

    if not contours:
        return result_markup

    # Keep the largest contour.
    contour = max(contours, key=cv2.contourArea)

    if cv2.contourArea(contour) < 10:
        return result_markup

    # Draw white (255) contour onto the grayscale markup layer.
    cv2.drawContours(
        result_markup,
        [contour],
        -1,
        128,
        thickness=thickness,
        lineType=cv2.LINE_8
    )

    #print(f"DEBUG: contours={len(contours)}, shape={result_markup.shape}, dtype={result_markup.dtype}, non_zero={np.count_nonzero(result_markup)}")
    return result_markup
