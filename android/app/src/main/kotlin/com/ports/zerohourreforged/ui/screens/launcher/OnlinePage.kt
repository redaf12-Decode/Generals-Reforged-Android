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
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.online.GameServer
import com.ports.zerohourreforged.online.NetworkFormat
import com.ports.zerohourreforged.online.NetworkKind
import com.ports.zerohourreforged.online.NetworkSnapshot
import com.ports.zerohourreforged.online.OnlineFailure
import com.ports.zerohourreforged.online.OnlineProblem
import com.ports.zerohourreforged.online.OnlineProfile
import com.ports.zerohourreforged.online.OnlineService
import com.ports.zerohourreforged.online.OnlineUiState
import com.ports.zerohourreforged.ui.components.HelpTopic
import com.ports.zerohourreforged.ui.components.InformationRow
import com.ports.zerohourreforged.ui.components.PrimaryActionButton
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.components.StatusCard
import com.ports.zerohourreforged.ui.components.StatusTone
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The launcher's Online page: the way into the game, the account, the site's servers, and the
 * phone's network.
 *
 * <p>The way into the game comes first, because it is the question the player opened the page to
 * answer: *Play online* carries the one button that starts the game on the chosen server, and when
 * no account is remembered that button opens the site's sign-in in the launcher first.  *Who am I*
 * follows, and it is the site's: the register page is the site's own, and the sign-in is the site's
 * page in a WebView so the account it shows can be written into the game's login file.  *Where do
 * I play* is the server section, which is the site's list with the state the site reports for each
 * server and the ping this phone measured.  *Can my phone reach it* is the network section, read
 * from the phone itself and refreshed as the radio changes.
 *
 * <p>Stateless like every other page: [state] is the controller's, and each callback is a request.
 * The page owns one thing only - the lifetime of the network reading, which starts when the page is
 * shown and stops when it is left.
 */
@Composable
internal fun ColumnScope.OnlinePage(
    state: OnlineUiState,
    onRefresh: () -> Unit,
    onChoose: (GameServer) -> Unit,
    onOpenSite: (String) -> Unit,
    onSignIn: () -> Unit,
    onStart: (GameServer) -> Unit,
    onSignInAndStart: (GameServer) -> Unit,
    onShown: () -> Unit,
    onHidden: () -> Unit,
) {
    // Only while the page is on screen: a network callback that outlives the page is a wake-up the
    // player never asked for, and the readings are only read here.
    DisposableEffect(Unit) {
        onShown()
        onDispose { onHidden() }
    }

    PlaySection(state = state, onStart = onStart, onSignInAndStart = onSignInAndStart)
    AccountSection(state = state, onOpenSite = onOpenSite, onSignIn = onSignIn)
    ServersSection(state = state, onRefresh = onRefresh, onChoose = onChoose)
    NetworkSection(network = state.network)
}

@Composable
private fun AccountSection(
    state: OnlineUiState,
    onOpenSite: (String) -> Unit,
    onSignIn: () -> Unit,
) {
    SectionContainer(
        title = stringResource(R.string.online_account_title),
        help = HelpTopic(R.string.online_help_title, R.string.online_help_body),
    ) {
        Text(
            text = stringResource(R.string.online_account_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        // The sign-in is the site's, so the only thing this page can honestly say is what the site
        // or the game left behind: the account the launcher wrote into the game's login file, the
        // account's own card, or why the last try was refused.
        val profile = state.profile
        val account = state.account
        val signedInAs = state.signedInAs
        when {
            profile?.failed == true -> {
                StatusCard(
                    tone = StatusTone.DANGER,
                    title = stringResource(
                        R.string.online_account_failed,
                        profile.code ?: stringResource(R.string.online_account_failed_unknown),
                    ),
                )
                profile.reason?.let { reason ->
                    Text(
                        text = stringResource(R.string.online_account_failed_reason, reason),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }

            profile?.hasCard == true -> AccountCard(profile)

            signedInAs != null -> StatusCard(
                tone = StatusTone.SUCCESS,
                title = stringResource(R.string.online_account_signed_in, signedInAs),
            )

            account != null -> {
                StatusCard(
                    tone = StatusTone.INFO,
                    title = stringResource(
                        R.string.online_account_remembered,
                        account.nick ?: account.login,
                    ),
                )
                Text(
                    text = stringResource(R.string.online_account_password_once),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
        PrimaryActionButton(
            text = stringResource(R.string.online_account_register),
            onClick = { onOpenSite(OnlineService.REGISTER) },
        )
        SecondaryActionButton(
            text = stringResource(R.string.online_account_sign_in),
            onClick = onSignIn,
        )
    }
}

/**
 * The account as the server described it at the sign-in: the nick, where the ladder puts it, its
 * record, its badges, and the server it was signed in to.
 *
 * <p>Every line is optional because the server sends what it keeps: a fresh account has no rating
 * yet, an older server sends no tier, and a player who hid their record sends no games.  Nothing is
 * invented for the missing ones.
 */
@Composable
private fun AccountCard(profile: OnlineProfile) {
    val nick = profile.nick ?: return
    InformationRow(label = stringResource(R.string.online_account_nick), value = nick)
    val standing = listOfNotNull(
        profile.tier?.let { stringResource(R.string.online_account_tier, it) },
        profile.rank?.let { stringResource(R.string.online_account_rank, it) },
    ).joinToString(" · ")
    if (standing.isNotEmpty()) {
        InformationRow(label = stringResource(R.string.online_account_standing), value = standing)
    }
    profile.rating?.let { rating ->
        InformationRow(label = stringResource(R.string.online_account_rating), value = rating.toString())
    }
    if (profile.wins != null && profile.losses != null) {
        InformationRow(
            label = stringResource(R.string.online_account_record),
            value = stringResource(R.string.online_account_record_value, profile.wins, profile.losses),
        )
    }
    profile.games?.let { games ->
        InformationRow(label = stringResource(R.string.online_account_games), value = games.toString())
    }
    profile.badges?.let { badges ->
        InformationRow(label = stringResource(R.string.online_account_badges), value = badges)
    }
    val signedInOn = listOfNotNull(profile.serverName, profile.serverCity).joinToString(" · ")
        .ifEmpty { profile.server.orEmpty() }
    if (signedInOn.isNotEmpty()) {
        InformationRow(label = stringResource(R.string.online_account_server), value = signedInOn)
    }
}

@Composable
private fun ServersSection(
    state: OnlineUiState,
    onRefresh: () -> Unit,
    onChoose: (GameServer) -> Unit,
) {
    SectionContainer(title = stringResource(R.string.online_servers_title)) {
        Text(
            text = stringResource(R.string.online_servers_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        when {
            state.problem != null && state.servers.isEmpty() -> StatusCard(
                tone = StatusTone.DANGER,
                title = problemText(state.problem),
            )

            // Nothing has been read yet: the page says it is asking rather than showing an empty
            // list that reads as "the site has no servers".
            !state.read -> StatusCard(
                tone = StatusTone.INFO,
                title = stringResource(R.string.online_servers_asking),
            )

            state.servers.isEmpty() -> StatusCard(
                tone = StatusTone.WARNING,
                title = stringResource(R.string.online_servers_none),
            )

            else -> {
                state.servers.forEach { server ->
                    ServerRow(
                        server = server,
                        chosen = server.name == state.chosenName,
                        onChoose = { onChoose(server) },
                    )
                }
                Text(
                    text = stringResource(R.string.online_servers_fetched, state.fetchMillis),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
        state.problem?.takeIf { state.servers.isNotEmpty() }?.let { problem ->
            StatusCard(tone = StatusTone.WARNING, title = problemText(problem))
        }
        PrimaryActionButton(
            text = stringResource(R.string.online_servers_refresh),
            onClick = onRefresh,
            busy = state.refreshing,
        )
    }
}

/**
 * One server: its name and region, what the site reports, and this phone's ping.
 *
 * <p>A server this phone could not reach is still shown - the site says it is up, so a silent host
 * is a fact worth seeing - but it is drawn muted and cannot be picked.
 */
@Composable
private fun ServerRow(server: GameServer, chosen: Boolean, onChoose: () -> Unit) {
    val detail = buildList {
        add(stringResource(R.string.online_servers_players, server.players))
        add(stringResource(R.string.online_servers_games, server.games))
        if (server.queue > 0) add(stringResource(R.string.online_servers_queue, server.queue))
        add(
            when {
                !server.online -> stringResource(R.string.online_servers_down)
                server.maintenance -> stringResource(R.string.online_servers_maintenance)
                server.pingMillis < 0 -> stringResource(R.string.online_servers_no_answer)
                else -> stringResource(R.string.online_servers_ping, server.pingMillis)
            },
        )
    }.joinToString(" · ")
    val name = if (server.region.isEmpty()) server.name else "${server.name} · ${server.region}"
    InformationRow(
        label = name,
        value = detail,
        stacked = true,
    )
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(bottom = MaterialTheme.spacing.small),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (chosen) {
            Text(
                text = stringResource(R.string.online_servers_chosen),
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.primary,
                modifier = Modifier.weight(1f),
            )
        } else {
            Spacer(Modifier.weight(1f))
        }
        SecondaryActionButton(
            text = stringResource(R.string.online_servers_choose),
            onClick = onChoose,
            enabled = server.usable,
        )
    }
}

/**
 * The way into the game, first on the page: the chosen server, whether a session is remembered, and
 * one button.
 *
 * <p>Signed in, the button starts the game with the server's own address
 * (`-online host:port -onlinelogin -onlineuser <login>`), so the engine resumes the session this
 * phone remembers instead of asking for it again.  Signed out, the same button opens the site's
 * sign-in page in the browser and the host starts the game when the player comes back - the engine
 * then captures the account on its own login screen, the only place the game sees a password.
 * It is the only way in that carries a server: the Home page's Play button starts the game offline,
 * where the online screens have no service to reach.
 */
@Composable
private fun PlaySection(
    state: OnlineUiState,
    onStart: (GameServer) -> Unit,
    onSignInAndStart: (GameServer) -> Unit,
) {
    val chosen = state.chosen
    val signedIn = state.signedInAs != null
    val account = state.account
    val profileName = account?.nick ?: state.profile?.nick
    val login = account?.login ?: state.signedInAs
    SectionContainer(title = stringResource(R.string.online_play_title)) {
        // The action first: this is the question the player opened the page to answer, and on a
        // short screen the explanation below must not push it out of sight.
        PrimaryActionButton(
            text = when {
                signedIn -> stringResource(R.string.online_play_start)
                account != null -> stringResource(R.string.online_play_continue)
                else -> stringResource(R.string.online_play_sign_in_start)
            },
            onClick = {
                chosen?.let { if (signedIn || account != null) onStart(it) else onSignInAndStart(it) }
            },
            enabled = chosen?.usable == true,
        )
        Text(
            text = stringResource(R.string.online_play_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        InformationRow(
            label = stringResource(R.string.online_play_server),
            value = chosen?.let { "${it.name} · ${it.host}:${it.port}" }
                ?: stringResource(R.string.online_play_no_server),
        )
        InformationRow(
            label = stringResource(R.string.online_play_connection),
            value = chosen?.takeIf { it.usable }
                ?.let { stringResource(R.string.online_play_connected, it.pingMillis) }
                ?: stringResource(R.string.online_play_not_connected),
        )
        InformationRow(
            label = stringResource(R.string.online_play_profile),
            value = profileName ?: stringResource(R.string.online_none),
        )
        InformationRow(
            label = stringResource(R.string.online_play_login),
            value = login ?: stringResource(R.string.online_none),
        )
        if (chosen != null && !chosen.usable) {
            StatusCard(tone = StatusTone.WARNING, title = stringResource(R.string.online_play_unusable))
        }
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
private fun bandwidthLabel(kbps: Int): String {
    val text = NetworkFormat.bandwidth(kbps)
    return text.ifEmpty { stringResource(R.string.online_none) }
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
    OnlineFailure.UNREACHABLE -> stringResource(R.string.online_problem_unreachable, problem.detail)
    OnlineFailure.HTTP_STATUS -> stringResource(R.string.online_problem_http, problem.detail)
    OnlineFailure.BAD_RESPONSE -> stringResource(R.string.online_problem_bad_response)
    OnlineFailure.NO_SERVERS -> stringResource(R.string.online_servers_none)
}
