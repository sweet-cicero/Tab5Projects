# Melexis MLX90640

The [Melexis driver](https://github.com/melexis/mlx90640-library/tree/f6be7ca1d4a55146b705f3d347f84b773b29cc86) uses the [Apache 2.0 license](LICENSE).

The Tab5 copy uses the PlatformIO directory layout and removes trailing spaces.
The calibration loops stop if the scale input is zero or negative.
The driver uses multiplication to avoid left shifts of negative calibration values.
The frame reader returns an error if data is unavailable or the auxiliary data fails validation.
The Port A driver supplies the I2C functions.
