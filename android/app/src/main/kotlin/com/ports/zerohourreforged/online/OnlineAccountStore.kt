/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

package com.ports.zerohourreforged.online

import android.content.Context
import android.util.Base64
import com.ports.zerohourreforged.BuildConfig
import org.json.JSONObject
import java.io.File
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties

/**
 * Where a linked account is kept: this app's preferences, and the engine's own credentials file.
 *
 * <p>Two places on purpose.  The preferences are the launcher's - the address, the account's name
 * and id, and the refresh token - and the file is the engine's: `GeneralsOnlineData/credentials.json`
 * below the game's user-data directory, the exact path and shape
 * `NGMP_OnlineServices_AuthInterface::GetCredentialsFilePath` and `SaveCredentials` read and write.
 * Linking an account in the launcher therefore links it in the game, and a session started from the
 * Play button logs in as the same player instead of asking again.
 *
 * <p>The refresh token is a credential, so it is never stored as written: [SecretSealer] wraps it in
 * a key the Android keystore holds and this process cannot export.  If no key can be made, nothing
 * is stored and the caller is told - a token in a plain preference file would be readable by any
 * tool with root, and a silent downgrade is worse than a visible failure.
 */
internal class OnlineAccountStore(
    context: Context,
    private val sealer: SecretSealer = KeystoreSealer(),
) {

    private val preferences = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE)

    /**
     * The address to call: what the player typed, or what this APK was built with.
     *
     * <p>The build value comes from `ZH_ONLINE_API` (see `app/build.gradle.kts`), which is the same
     * variable the engine's online client reads, so one distributor setting reaches both halves.
     */
    fun apiBase(): String {
        val stored = OnlineEndpoint.normalise(preferences.getString(KEY_API_BASE, null))
        if (stored.isNotEmpty()) return stored
        return OnlineEndpoint.normalise(BuildConfig.ONLINE_API)
    }

    /** The page a player signs in on; blank means the service's own root. */
    fun signInPage(): String {
        val stored = OnlineEndpoint.normalise(preferences.getString(KEY_SIGN_IN_PAGE, null))
        if (stored.isNotEmpty()) return stored
        return OnlineEndpoint.normalise(BuildConfig.ONLINE_LOGIN)
    }

    /** Persists the addresses; an empty value removes the override and falls back to the build's. */
    fun saveEndpoints(apiBase: String, signInPage: String) {
        val base = OnlineEndpoint.normalise(apiBase)
        val page = OnlineEndpoint.normalise(signInPage)
        preferences.edit()
            .putString(KEY_API_BASE, base)
            .putString(KEY_SIGN_IN_PAGE, page)
            .apply()
    }

    fun account(): OnlineAccount? {
        val sealed = preferences.getString(KEY_REFRESH_TOKEN, null) ?: return null
        val token = sealer.open(sealed) ?: return null
        if (token.isEmpty()) return null
        val userId = preferences.getLong(KEY_USER_ID, -1L)
        if (userId < 0) return null
        return OnlineAccount(
            userId = userId,
            displayName = preferences.getString(KEY_DISPLAY_NAME, null).orEmpty(),
            refreshToken = token,
        )
    }

    fun linkedAtMillis(): Long = preferences.getLong(KEY_LINKED_AT, 0L)

    /**
     * Keeps [account], or reports that it could not be kept securely.
     *
     * <p>Returns false rather than storing the token unsealed; the page turns that into a failure
     * the player can see.
     */
    fun saveAccount(account: OnlineAccount, nowMillis: Long): Boolean {
        val sealed = sealer.seal(account.refreshToken) ?: return false
        preferences.edit()
            .putString(KEY_REFRESH_TOKEN, sealed)
            .putLong(KEY_USER_ID, account.userId)
            .putString(KEY_DISPLAY_NAME, account.displayName)
            .putLong(KEY_LINKED_AT, nowMillis)
            .apply()
        return true
    }

    fun clearAccount() {
        preferences.edit()
            .remove(KEY_REFRESH_TOKEN)
            .remove(KEY_USER_ID)
            .remove(KEY_DISPLAY_NAME)
            .remove(KEY_LINKED_AT)
            .apply()
    }

    /** Where the engine reads the session from, whether or not the file is there yet. */
    fun credentialsFile(userDataRoot: File?): File? {
        if (userDataRoot == null) return null
        return File(File(userDataRoot, CREDENTIALS_DIR), CREDENTIALS_FILE)
    }

    /**
     * Hands the session to the engine: writes the refresh token where its online client looks.
     *
     * <p>Written to a temporary file and renamed into place, exactly as `SaveCredentials` does, so a
     * failure halfway through never leaves the engine a truncated credential to read.
     */
    fun writeGameCredentials(userDataRoot: File?, refreshToken: String): File? {
        val target = credentialsFile(userDataRoot) ?: return null
        if (refreshToken.isEmpty()) return null
        val directory = target.parentFile ?: return null
        if (!directory.isDirectory && !directory.mkdirs()) return null
        val payload = JSONObject().put("refresh_token", refreshToken).toString(1)
        val temporary = File(directory, "$CREDENTIALS_FILE.tmp")
        return try {
            temporary.writeText(payload, Charsets.UTF_8)
            if (temporary.renameTo(target)) {
                target
            } else {
                temporary.delete()
                null
            }
        } catch (_: Exception) {
            temporary.delete()
            null
        }
    }

    /** Forgets the engine's copy of the session as well; true when no file is left behind. */
    fun removeGameCredentials(userDataRoot: File?): Boolean {
        val target = credentialsFile(userDataRoot) ?: return false
        return !target.exists() || target.delete()
    }

    private companion object {
        /** Its own file, so it never collides with the graphics, appearance or folder stores. */
        const val PREFERENCES = "online"

        const val KEY_API_BASE = "api_base"
        const val KEY_SIGN_IN_PAGE = "sign_in_page"
        const val KEY_REFRESH_TOKEN = "refresh_token"
        const val KEY_USER_ID = "user_id"
        const val KEY_DISPLAY_NAME = "display_name"
        const val KEY_LINKED_AT = "linked_at"

        /** The engine's own directory and file names; see `OnlineServices_Auth.cpp`. */
        const val CREDENTIALS_DIR = "GeneralsOnlineData"
        const val CREDENTIALS_FILE = "credentials.json"
    }
}

/** Seals and opens one secret with a key the platform holds. */
internal interface SecretSealer {
    fun seal(plain: String): String?
    fun open(sealed: String): String?
}

/**
 * [SecretSealer] over the Android keystore: AES-256-GCM, key non-exportable.
 *
 * <p>The key is created on first use and lives in the keystore, so the ciphertext in the preference
 * file is useless on another device and to anything that can read the file but not the key.  Every
 * failure - a keystore that will not initialise, a key invalidated by a lock-screen change - is
 * reported as null, which the store turns into "not saved" rather than a silent plaintext fallback.
 */
internal class KeystoreSealer(
    private val alias: String = DEFAULT_ALIAS,
) : SecretSealer {

    override fun seal(plain: String): String? = try {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, key())
        val sealed = cipher.doFinal(plain.toByteArray(Charsets.UTF_8))
        Base64.encodeToString(cipher.iv + sealed, Base64.NO_WRAP)
    } catch (_: Exception) {
        null
    }

    override fun open(sealed: String): String? = try {
        val bytes = Base64.decode(sealed, Base64.NO_WRAP)
        if (bytes.size <= IV_BYTES) {
            null
        } else {
            val cipher = Cipher.getInstance(TRANSFORMATION)
            cipher.init(
                Cipher.DECRYPT_MODE,
                key(),
                GCMParameterSpec(TAG_BITS, bytes, 0, IV_BYTES),
            )
            String(cipher.doFinal(bytes, IV_BYTES, bytes.size - IV_BYTES), Charsets.UTF_8)
        }
    } catch (_: Exception) {
        null
    }

    private fun key(): SecretKey {
        val store = KeyStore.getInstance(KEYSTORE).apply { load(null) }
        val existing = (store.getEntry(alias, null) as? KeyStore.SecretKeyEntry)?.secretKey
        if (existing != null) return existing
        val generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE)
        generator.init(
            KeyGenParameterSpec.Builder(alias, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build(),
        )
        return generator.generateKey()
    }

    private companion object {
        const val KEYSTORE = "AndroidKeyStore"
        const val DEFAULT_ALIAS = "zh_online_refresh_token"
        const val TRANSFORMATION = "AES/GCM/NoPadding"

        /** GCM's own nonce length, which is what the platform generates. */
        const val IV_BYTES = 12
        const val TAG_BITS = 128
    }
}
