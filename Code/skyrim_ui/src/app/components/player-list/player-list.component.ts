import { ChangeDetectionStrategy, Component } from '@angular/core';
import { combineLatest, Observable, pluck, ReplaySubject, share } from 'rxjs';
import { map } from 'rxjs/operators';
import { ClientService } from 'src/app/services/client.service';
import { GroupService } from 'src/app/services/group.service';
import { PlayerListService } from 'src/app/services/player-list.service';
import { TradeService } from 'src/app/services/trade.service';
import { BloodlineService } from 'src/app/services/bloodline.service';
import { BloodGift, canReceive, giftsOf } from '../../models/bloodline';
import { Player } from '../../models/player';

@Component({
  selector: 'app-player-list',
  templateUrl: './player-list.component.html',
  styleUrls: ['./player-list.component.scss'],
  changeDetection: ChangeDetectionStrategy.OnPush,
  standalone: false,
})
export class PlayerListComponent {
  playerList$: Observable<(Player & { isMember: boolean })[]>;
  playerListLength$: Observable<number>;
  isPartyLeader$: Observable<boolean>;
  isTrading$: Observable<boolean>;
  readonly giftLabels: Record<BloodGift, string> = {
    [BloodGift.VampireBite]: 'COMPONENT.PARTY_LIST.ASK_BITE',
    [BloodGift.VampireLordBite]: 'COMPONENT.PARTY_LIST.ASK_LORD_BITE',
    [BloodGift.WerewolfBlood]: 'COMPONENT.PARTY_LIST.ASK_BLOOD',
  };
  private readonly giftsByPlayer = new Map<number, Observable<BloodGift[]>>();

  constructor(
    private readonly playerListService: PlayerListService,
    private readonly clientService: ClientService,
    private readonly groupService: GroupService,
    private readonly tradeService: TradeService,
    private readonly bloodlineService: BloodlineService,
  ) {
    this.isTrading$ = this.tradeService.session.pipe(map(s => !!s));
    this.playerList$ = combineLatest([
      this.playerListService.playerList.asObservable().pipe(pluck('players')),
      this.groupService.group.asObservable().pipe(pluck('members')),
    ]).pipe(
      map(([players, members]) => {
        if (!players) {
          return [];
        }
        return players.map(player => ({
          ...player,
          isMember: members.includes(player.id),
        }));
      }),
      share({
        connector: () => new ReplaySubject(1),
        resetOnRefCountZero: true,
      }),
    );
    this.playerListLength$ = this.playerList$.pipe(
      map(players => players?.length ?? 0),
    );
    this.isPartyLeader$ = this.groupService.group.asObservable().pipe(
      map(
        group =>
          group.isEnabled && group.owner == this.clientService.localPlayerId,
      ),
      share({
        connector: () => new ReplaySubject(1),
        resetOnRefCountZero: true,
      }),
    );
  }

  public sendPartyInvite(inviteeId: number) {
    this.playerListService.sendPartyInvite(inviteeId);
  }

  public sendTradeInvite(playerId: number) {
    this.tradeService.invite(playerId);
  }

  /** What this player can give us that we can take: a vampire's bite, a Vampire Lord's bite, a werewolf's blood. */
  public giftsOf(playerId: number): Observable<BloodGift[]> {
    let gifts = this.giftsByPlayer.get(playerId);
    if (!gifts) {
      gifts = combineLatest([
        this.bloodlineService.players,
        this.bloodlineService.self,
      ]).pipe(
        map(([players, self]) =>
          giftsOf(players[playerId]).filter(gift => canReceive(self, gift)),
        ),
      );
      this.giftsByPlayer.set(playerId, gifts);
    }
    return gifts;
  }

  public askForGift(playerId: number, gift: BloodGift) {
    this.bloodlineService.ask(playerId, gift);
  }
}
