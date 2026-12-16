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

package com.ports.zerohourreforged.ui.screens.launcher

import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextAlign
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.online.ChatRoom
import com.ports.zerohourreforged.online.LinkState
import com.ports.zerohourreforged.online.Match
import com.ports.zerohourreforged.online.NetworkKind
import com.ports.zerohourreforged.online.NetworkSnapshot
import com.ports.zerohourreforged.online.NetworkFormat
import com.ports.zerohourreforged.online.OnlineEndpoint
import com.ports.zerohourreforged.online.OnlineFailure
import com.ports.zerohourreforged.online.OnlineProblem
import com.ports.zerohourreforged.online.OnlineUiState
import com.ports.zerohourreforged.online.StagingRoom
import com.ports.zerohourreforged.ui.components.HelpTopic
import com.ports.zerohourreforged.ui.components.InformationRow
import com.ports.zerohourreforged.ui.components.PrimaryActionButton
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.components.StatusCard
import com.ports.zerohourreforged.ui.components.StatusTone
import com.ports.zerohourreforged.ui.theme.spacing
import java.text.DateFormat
import java.util.Date

/**
 * The launcher's Online page: the account, the service, the phone's network, and the sessions.
 *
 * <p>Four sections in the order a player asks the questions.  *Who am I* is the account, and it is
 * the only one that changes the game: linking writes the session into the engine's own credentials
 * file, so the Play button starts signed in.  *Is the service there* is the server section, one
 * round of `ServiceConfig` and `MOTD` with the round trip that took.  *Is my phone able to reach it*
 * is the network section, read from the phone itself and refreshed as the radio changes.  *What is
 * on offer* is the sessions section - the chat rooms, the staging rooms and the matches in progress,
 * each with the sync figure the service measured for it.
 *
 * <p>Stateless like every other page: [state] is the controller's, and each callback is a request.
 * The page owns two things only - the address fields the player is typing, and the lifetime of the
 * network reading, which starts when the page is shown and stops when it is left.
 */
@Composable
internal fun ColumnScope.OnlinePage(
    state: OnlineUiState,
    onLink: () -> Unit,
    onCancelLink: () -> Unit,
    onUnlink: () -> Unit,
    onRefresh: () -> Unit,
    onSaveEndpoints: (String, String) -> Unit,
    onOpenSignIn: (String) -> Unit,
    onShown: () -> Unit,
    onHidden: () -> Unit,
) {
    // Only while the page is on screen: a network callback that outlives the page is a wake-up the
    // player never asked for, and the readings are only read here.
    DisposableEffect(Unit) {
        onShown()
        onDispose { onHidden() }
    }

    AccountSection(
        state = state,
        onLink = onLink,
        onCancelLink = onCancelLink,
        onUnlink = onUnlink,
        onOpenSignIn = onOpenSignIn,
    )
    AddressSection(state = state, onSaveEndpoints = onSaveEndpoints)
    ServerSection(state = state, onRefresh = onRefresh)
    NetworkSection(network = state.network)
    SessionsSection(state = state, onRefresh = onRefresh)
}

@Composable
private fun AccountSection(
    state: OnlineUiState,
    onLink: () -> Unit,
    onCancelLink: () -> Unit,
    onUnlink: () -> Unit,
    onOpenSignIn: (String) -> Unit,
) {
    val account = state.account
    val link = state.link
    SectionContainer(
        title = stringResource(R.string.online_account_title),
        help = HelpTopic(R.string.online_help_title, R.string.online_help_body),
    ) {
        val tone = when {
            account != null -> StatusTone.SUCCESS
            !state.configured -> StatusTone.INFO
            else -> StatusTone.WARNING
        }
        val title = when {
            account != null -> account.displayName
            !state.configured -> stringResource(R.string.online_problem_not_configured)
            else -> stringResource(R.string.online_account_link)
        }
        val detail = when {
            account != null -> stringResource(R.string.online_account_body_linked)
            !state.configured -> stringResource(R.string.online_account_body_unconfigured)
            else -> stringResource(R.string.online_account_body_unlinked)
        }
        StatusCard(tone = tone, title = title, detail = detail)

        // The card above already says an address is missing; repeating it would be noise.
        state.problem?.takeIf { it.kind != OnlineFailure.NOT_CONFIGURED }?.let { problem ->
            StatusCard(
                tone = StatusTone.DANGER,
                title = problemText(problem),
            )
        }

        if (link is LinkState.Waiting) {
            Text(
                text = stringResource(R.string.online_account_code_title),
                style = MaterialTheme.typography.titleMedium,
            )
            SelectionContainer {
                Text(
                    text = link.code,
                    modifier = Modifier.fillMaxWidth(),
                    style = MaterialTheme.typography.headlineSmall,
                    fontFamily = FontFamily.Monospace,
                    textAlign = TextAlign.Center,
                )
            }
            Text(
                text = stringResource(R.string.online_account_code_body),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Text(
                text = stringResource(R.string.online_account_waiting),
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.primary,
            )
            PrimaryActionButton(
                text = stringResource(R.string.online_account_open_sign_in),
                onClick = { onOpenSignIn(link.code) },
            )
            SecondaryActionButton(
                text = stringResource(R.string.online_account_cancel),
                onClick = onCancelLink,
            )
        } else if (account == null) {
            PrimaryActionButton(
                text = stringResource(R.string.online_account_link),
                onClick = onLink,
                enabled = state.configured,
                busy = state.refreshing,
            )
        } else {
            InformationRow(
                label = stringResource(R.string.online_account_id),
                value = account.userId.toString(),
            )
            InformationRow(
                label = stringResource(R.string.online_account_linked_at),
                value = timeLabel(state.linkedAtMillis),
            )
            InformationRow(
                label = stringResource(R.string.online_account_credentials),
                value = state.credentialsPath,
                stacked = true,
            )
            SecondaryActionButton(
                text = stringResource(R.string.online_account_unlink),
                onClick = onUnlink,
            )
        }
    }
}

@Composable
private fun AddressSection(
    state: OnlineUiState,
    onSaveEndpoints: (String, String) -> Unit,
) {
    // Re-seeded whenever the saved address changes, so a save shows the normalised value and a
    // build-time default appears in the field without the player typing it.
    var base by rememberSaveable(state.apiBase) { mutableStateOf(state.apiBase) }
    var page by rememberSaveable(state.signInPage) { mutableStateOf(state.signInPage) }
    var invalid by rememberSaveable { mutableStateOf(false) }

    SectionContainer(title = stringResource(R.string.online_address_title)) {
        Text(
            text = stringResource(R.string.online_address_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        OutlinedTextField(
            value = base,
            onValueChange = {
                base = it
                invalid = false
            },
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = MaterialTheme.spacing.touchTarget),
            label = { Text(stringResource(R.string.online_address_api)) },
            singleLine = true,
            isError = invalid,
            shape = MaterialTheme.shapes.medium,
        )
        OutlinedTextField(
            value = page,
            onValueChange = { page = it },
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = MaterialTheme.spacing.touchTarget),
            label = { Text(stringResource(R.string.online_address_sign_in)) },
            singleLine = true,
            shape = MaterialTheme.shapes.medium,
        )
        if (invalid) {
            Text(
                text = stringResource(R.string.online_address_invalid),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.error,
            )
        }
        PrimaryActionButton(
            text = stringResource(R.string.online_address_save),
            onClick = {
                if (base.isNotBlank() && !OnlineEndpoint.isConfigured(base)) {
                    invalid = true
                } else {
                    invalid = false
                    onSaveEndpoints(base, page)
                }
            },
        )
    }
}

@Composable
private fun ServerSection(state: OnlineUiState, onRefresh: () -> Unit) {
    val server = state.server
    SectionContainer(title = stringResource(R.string.online_server_title)) {
        when {
            server == null -> StatusCard(
                tone = StatusTone.INFO,
                title = stringResource(R.string.online_server_never),
            )

            server.reachable -> StatusCard(
                tone = StatusTone.SUCCESS,
                title = stringResource(R.string.online_server_reachable),
            )

            else -> StatusCard(
                tone = StatusTone.DANGER,
                title = stringResource(R.string.online_server_unreachable),
                detail = state.problem?.let { problemText(it) },
            )
        }
        InformationRow(
            label = stringResource(R.string.online_server_host),
            value = OnlineEndpoint.host(state.apiBase).ifBlank { null },
        )
        InformationRow(
            label = stringResource(R.string.online_server_round_trip),
            value = server?.let { millisLabel(it.roundTripMillis) },
        )
        InformationRow(
            label = stringResource(R.string.online_server_checked),
            value = server?.let { timeLabel(it.checkedAtMillis) },
        )
        server?.motd?.let { motd ->
            InformationRow(
                label = stringResource(R.string.online_server_motd),
                value = motd,
                stacked = true,
            )
        }
        server?.flags?.let { flags ->
            InformationRow(
                label = stringResource(R.string.online_server_relay),
                value = yesNo(flags.relayAllTraffic),
            )
            InformationRow(
                label = stringResource(R.string.online_server_migration),
                value = yesNo(flags.hostMigration),
            )
        }
        PrimaryActionButton(
            text = stringResource(R.string.online_server_refresh),
            onClick = onRefresh,
            enabled = state.configured,
            busy = state.refreshing,
        )
    }
}

@Composable
private fun NetworkSection(network: NetworkSnapshot) {
    SectionContainer(title = stringResource(R.string.online_network_title)) {
        Text(
            text = stringResource(R.string.online_network_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        InformationRow(
            label = stringResource(R.string.online_network_transport),
            value = networkKindLabel(network.kind),
        )
        InformationRow(
            label = stringResource(R.string.online_network_internet),
            value = if (network.validated) {
                stringResource(R.string.online_network_validated)
            } else {
                stringResource(R.string.online_network_not_validated)
            },
        )
        InformationRow(
            label = stringResource(R.string.online_network_metered),
            value = if (network.metered) {
                stringResource(R.string.online_network_metered_yes)
            } else {
                stringResource(R.string.online_network_metered_no)
            },
        )
        InformationRow(
            label = stringResource(R.string.online_network_down),
            value = bandwidthLabel(network.downstreamKbps),
        )
        InformationRow(
            label = stringResource(R.string.online_network_up),
            value = bandwidthLabel(network.upstreamKbps),
        )
        if (network.kind == NetworkKind.WIFI) {
            InformationRow(
                label = stringResource(R.string.online_network_wifi_signal),
                value = network.wifiRssiDbm?.let { "$it dBm" },
            )
            InformationRow(
                label = stringResource(R.string.online_network_wifi_link),
                value = network.wifiLinkMbps?.let { "$it Mbit/s" },
            )
        }
        if (network.kind == NetworkKind.CELLULAR) {
            InformationRow(
                label = stringResource(R.string.online_network_cell_generation),
                value = network.cellularGeneration,
            )
            InformationRow(
                label = stringResource(R.string.online_network_cell_signal),
                value = network.cellularDbm?.let { "$it dBm" },
            )
        }
    }
}

@Composable
private fun SessionsSection(state: OnlineUiState, onRefresh: () -> Unit) {
    val sessions = state.sessions
    SectionContainer(title = stringResource(R.string.online_sessions_title)) {
        Text(
            text = stringResource(R.string.online_sessions_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        if (sessions == null) {
            Text(
                text = stringResource(R.string.online_sessions_empty),
                style = MaterialTheme.typography.bodyMedium,
            )
        } else {
            InformationRow(
                label = stringResource(R.string.online_sessions_chat_rooms),
                value = stringResource(
                    R.string.online_sessions_chat_rooms_value,
                    sessions.chatRooms.size,
                    sessions.chatRoomsMillis,
                ),
            )
            chatRoomNames(sessions.chatRooms).takeIf { it.isNotEmpty() }?.let { names ->
                Text(
                    text = names,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            Text(
                text = stringResource(R.string.online_sessions_rooms),
                style = MaterialTheme.typography.titleSmall,
            )
            if (sessions.rooms.isEmpty()) {
                Text(
                    text = stringResource(R.string.online_sessions_empty),
                    style = MaterialTheme.typography.bodyMedium,
                )
            } else {
                sessions.rooms.forEach { room -> StagingRoomRow(room) }
            }
            Text(
                text = stringResource(R.string.online_sessions_fetched, sessions.roomsMillis),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )

            Text(
                text = stringResource(R.string.online_sessions_matches),
                style = MaterialTheme.typography.titleSmall,
            )
            if (sessions.matches.isEmpty()) {
                Text(
                    text = stringResource(R.string.online_sessions_empty),
                    style = MaterialTheme.typography.bodyMedium,
                )
            } else {
                sessions.matches.forEach { match -> MatchRow(match) }
            }
            Text(
                text = stringResource(R.string.online_sessions_fetched, sessions.matchesMillis),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        PrimaryActionButton(
            text = stringResource(R.string.online_sessions_refresh),
            onClick = onRefresh,
            enabled = state.configured,
            busy = state.refreshing,
        )
    }
}

@Composable
private fun StagingRoomRow(room: StagingRoom) {
    val players = stringResource(R.string.online_sessions_players, room.players, room.maxPlayers)
    val sync = syncLabel(room.syncMillis)
    val password = if (room.passworded) {
        stringResource(R.string.online_sessions_passworded)
    } else {
        null
    }
    val detail = listOfNotNull(room.map.ifBlank { null }, players, sync, password)
        .joinToString(" · ")
    InformationRow(label = room.name, value = detail, stacked = true)
}

@Composable
private fun MatchRow(match: Match) {
    val players = stringResource(R.string.online_sessions_players, match.players, match.maxPlayers)
    val sync = syncLabel(match.syncMillis)
    val detail = listOfNotNull(match.map.ifBlank { null }, players, sync).joinToString(" · ")
    InformationRow(label = match.name, value = detail, stacked = true)
}

/** The service's own sync figure, or that it did not report one; never a zero that reads as instant. */
@Composable
private fun syncLabel(millis: Int): String = if (millis < 0) {
    stringResource(R.string.online_sessions_sync_unknown)
} else {
    stringResource(R.string.online_sessions_sync, millis)
}

@Composable
private fun millisLabel(value: Long): String = stringResource(R.string.online_millis, value.toInt())

@Composable
private fun bandwidthLabel(kbps: Int): String {
    val text = NetworkFormat.bandwidth(kbps)
    return text.ifEmpty { stringResource(R.string.online_none) }
}

@Composable
private fun timeLabel(millis: Long): String = if (millis <= 0L) {
    stringResource(R.string.online_none)
} else {
    DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT).format(Date(millis))
}

@Composable
private fun yesNo(value: Boolean): String = if (value) {
    stringResource(R.string.online_yes)
} else {
    stringResource(R.string.online_no)
}

@Composable
private fun networkKindLabel(kind: NetworkKind): String = stringResource(
    when (kind) {
        NetworkKind.NONE -> R.string.online_network_kind_none
        NetworkKind.WIFI -> R.string.online_network_kind_wifi
        NetworkKind.CELLULAR -> R.string.online_network_kind_cellular
        NetworkKind.ETHERNET -> R.string.online_network_kind_ethernet
        NetworkKind.VPN -> R.string.online_network_kind_vpn
        NetworkKind.OTHER -> R.string.online_network_kind_other
    },
)

@Composable
private fun problemText(problem: OnlineProblem): String = when (problem.kind) {
    OnlineFailure.NOT_CONFIGURED -> stringResource(R.string.online_problem_not_configured)
    OnlineFailure.UNREACHABLE -> stringResource(R.string.online_problem_unreachable, problem.detail)
    OnlineFailure.HTTP_STATUS -> stringResource(R.string.online_problem_http, problem.detail)
    OnlineFailure.BAD_RESPONSE -> stringResource(R.string.online_problem_bad_response)
    OnlineFailure.LOGIN_CODE -> stringResource(R.string.online_problem_login_code, problem.detail)
    OnlineFailure.LOGIN_FAILED -> stringResource(R.string.online_problem_login_failed, problem.detail)
    OnlineFailure.NO_ACCOUNT -> stringResource(R.string.online_problem_no_account)
    OnlineFailure.STORAGE -> stringResource(R.string.online_problem_storage)
}

private fun chatRoomNames(rooms: List<ChatRoom>): String = rooms.joinToString(", ") { it.name }
