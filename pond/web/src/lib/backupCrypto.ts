// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Allan & Contributors

/*
 * Open, client-side authenticated encryption for WaveOS configuration backups.
 *
 * Binary envelope (.waveos, and ReefOS's .reefos):
 *   bytes  0..7   ASCII magic "REEFOS01"
 *   bytes  8..23  16-byte random PBKDF2 salt
 *   bytes 24..35  12-byte random AES-GCM IV / nonce
 *   bytes 36..end AES-256-GCM ciphertext + 16-byte auth tag
 *
 * Key derivation: PBKDF2-HMAC-SHA256, 200,000 iterations, 256-bit AES key.
 * Decrypt offline with tools/decrypt-backup.py (no vendor lock-in).
 */

const MAGIC = new TextEncoder().encode("REEFOS01");
const SALT_LEN = 16;
const IV_LEN = 12;
const TAG_LEN = 16;
const HEADER_LEN = MAGIC.length + SALT_LEN + IV_LEN;
const PBKDF2_ITER = 200_000;

export const hasWebCrypto = (): boolean =>
  typeof globalThis.crypto !== "undefined" && typeof globalThis.crypto.subtle !== "undefined";

export function isEncryptedBackup(data: ArrayBuffer | Uint8Array): boolean {
  const bytes = data instanceof Uint8Array ? data : new Uint8Array(data);
  if (bytes.byteLength < HEADER_LEN + TAG_LEN) return false;
  for (let i = 0; i < MAGIC.length; i++) {
    if (bytes[i] !== MAGIC[i]) return false;
  }
  return true;
}

async function deriveKey(
  passphrase: string,
  salt: Uint8Array,
  usage: KeyUsage,
): Promise<CryptoKey> {
  const raw = new TextEncoder().encode(passphrase);
  const base = await crypto.subtle.importKey("raw", raw, "PBKDF2", false, ["deriveKey"]);
  return crypto.subtle.deriveKey(
    { name: "PBKDF2", salt: salt as BufferSource, iterations: PBKDF2_ITER, hash: "SHA-256" },
    base,
    { name: "AES-GCM", length: 256 },
    false,
    [usage],
  );
}

export async function encryptBackup(plain: ArrayBuffer, passphrase: string): Promise<Uint8Array> {
  if (!hasWebCrypto()) {
    throw new Error("Browser Web Crypto requires HTTPS.");
  }
  const salt = crypto.getRandomValues(new Uint8Array(SALT_LEN));
  const iv = crypto.getRandomValues(new Uint8Array(IV_LEN));
  const key = await deriveKey(passphrase, salt, "encrypt");
  const cipher = new Uint8Array(await crypto.subtle.encrypt({ name: "AES-GCM", iv }, key, plain));
  const out = new Uint8Array(HEADER_LEN + cipher.byteLength);
  out.set(MAGIC, 0);
  out.set(salt, MAGIC.length);
  out.set(iv, MAGIC.length + SALT_LEN);
  out.set(cipher, HEADER_LEN);
  return out;
}

export async function decryptBackup(data: ArrayBuffer, passphrase: string): Promise<Uint8Array> {
  if (!hasWebCrypto()) {
    throw new Error("Decrypting backups requires HTTPS.");
  }
  const bytes = new Uint8Array(data);
  if (!isEncryptedBackup(bytes)) {
    throw new Error("File is not a valid encrypted backup.");
  }
  const salt = bytes.slice(MAGIC.length, MAGIC.length + SALT_LEN);
  const iv = bytes.slice(MAGIC.length + SALT_LEN, HEADER_LEN);
  const cipher = bytes.slice(HEADER_LEN);
  const key = await deriveKey(passphrase, salt, "decrypt");
  try {
    const plain = await crypto.subtle.decrypt({ name: "AES-GCM", iv }, key, cipher);
    return new Uint8Array(plain);
  } catch {
    throw new Error("Wrong passphrase or corrupted backup.");
  }
}
