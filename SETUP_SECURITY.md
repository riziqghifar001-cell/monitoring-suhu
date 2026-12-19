# Konfigurasi akses dan kredensial

## Dashboard dan API

1. Gunakan `.env.example` sebagai daftar variabel; tambahkan nilai yang belum ada ke `.env.local` tanpa menimpa konfigurasi yang sudah tersimpan.
2. Isi URL Supabase dan service-role key hanya di environment server.
3. Dashboard dan API tidak meminta token akses. Siapa pun yang dapat mengakses deployment dapat membaca data dan mengirim perintah kontrol AC; gunakan hanya di jaringan tepercaya atau lindungi deployment dengan kontrol akses. HTTPS saja tidak mencegah akses oleh orang lain.

Server Node lokal hanya mendengarkan `127.0.0.1`. Untuk akses jarak jauh, gunakan deployment HTTPS atau reverse proxy HTTPS; jangan mengekspos server HTTP lokal ke jaringan.

## ESP32

1. Salin `firmware/v8-1/secrets.h.example` menjadi `firmware/v8-1/secrets.h`.
2. Isi SSID, kata sandi Wi-Fi, dan token perangkat. `secrets.h` diabaikan oleh Git.
3. Perbarui secret `DEVICE_TOKEN` pada Supabase Edge Function dengan token perangkat baru yang sama, lalu unggah firmware.
4. Firmware memverifikasi HTTPS menggunakan CA bundle bawaan ESP32 Arduino. Versi core harus menyediakan `useBuiltinCACertBundle()`.

Kredensial Wi-Fi dan token perangkat yang pernah tertanam di firmware lama harus dirotasi. Menghapusnya dari versi saat ini tidak menghapus nilai dari riwayat Git.
