#pragma once

// Motor (SDK) sürümü: tek kaynak burasıdır. game.json "engineVersion" alanı projenin yazıldığı sürümü tutar.
// Uyum kuralı (Semantic Versioning 2.0.0, semver.org, §4 ve §8): 0.x sürümlerinde alt sürüm (0.X) uyumluluğu bozabilir,
// bu yüzden aynı olmalıdır; 1.0'dan sonra ana sürüm aynı ve projenin alt sürümü SDK'nınkinden küçük ya da eşit olmalıdır.
// extras/tools/build_sdk.py bu satırı okur: biçimi değiştirmeyin.
#define NEBULA_ENGINE_VERSION "0.1.0"
