# Ultrasonic ToF — host correlation reference

This independently written streaming integer baseline is an executable reference
for later target validation. It establishes correlation semantics; no speedup,
RAM reduction or target implementation is claimed.

Signed int16 samples/template, exact full dot product with conservative signed int64 bound, final saturation only, absolute peak, earliest tie, explicit invalid reason. The full returned correlation trace is diagnostic output. It is not a RAM or cycle claim for a target implementation.

```sh
python3 -m unittest discover -s experimental/ultrasonic-tof -p 'test_*.py' -v
```

Reuse an existing ADC/DMA acquisition backend only where its exact-device contracts fit. The public [Microchip ultrasonic reference design](https://www.microchip.com/en-us/tools-resources/reference-designs/time-of-flight-distance-measurement-with-ultrasonic-sensing) uses coarse/fine acquisition as a comparison point. Establish actual echo/template, trigger and transducer/AFE requirements, numeric scale, peak/invalid semantics, acquisition and compute deadlines before target adoption. No target firmware, physical distance measurement or HIL is provided by this reference. Exact dsPIC target bindings belong in the existing target directories; do not duplicate ADC drivers.
