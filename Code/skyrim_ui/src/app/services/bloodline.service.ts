import { Injectable, NgZone, OnDestroy } from '@angular/core';
import { faDroplet, faTooth } from '@fortawesome/free-solid-svg-icons';
import { BehaviorSubject } from 'rxjs';
import { environment } from '../../environments/environment';
import {
  BloodGift,
  Bloodline,
  BloodlineCloseReason,
} from '../models/bloodline';
import { PlayerListService } from './player-list.service';
import { PopupNotificationService } from './popup-notification.service';

const ASKED_MESSAGES: Record<BloodGift, string> = {
  [BloodGift.VampireBite]: 'SERVICE.BLOODLINE.ASKED_BITE',
  [BloodGift.VampireLordBite]: 'SERVICE.BLOODLINE.ASKED_LORD_BITE',
  [BloodGift.WerewolfBlood]: 'SERVICE.BLOODLINE.ASKED_BLOOD',
};

const EVENTS = [
  'bloodlineSelf',
  'bloodlineState',
  'bloodlineAsked',
  'bloodlineClosed',
] as const;

/**
 * Sharing vampirism and lycanthropy: asking a vampire, a Vampire Lord or a werewolf for their bite or blood, and
 * answering when someone asks us. The game shows what happened on the HUD; this only offers the requests.
 */
@Injectable({
  providedIn: 'root',
})
export class BloodlineService implements OnDestroy {
  /** Every other player's bloodline, by player id. */
  public readonly players = new BehaviorSubject<Record<number, Bloodline>>({});
  public readonly self = new BehaviorSubject<Bloodline>(Bloodline.None);

  constructor(
    private readonly zone: NgZone,
    private readonly playerListService: PlayerListService,
    private readonly popupNotificationService: PopupNotificationService,
  ) {
    skyrimtogether.on('bloodlineSelf', this.onSelf.bind(this));
    skyrimtogether.on('bloodlineState', this.onState.bind(this));
    skyrimtogether.on('bloodlineAsked', this.onAsked.bind(this));
    skyrimtogether.on('bloodlineClosed', this.onClosed.bind(this));
  }

  ngOnDestroy(): void {
    for (const event of EVENTS) {
      skyrimtogether.off(event);
    }
  }

  public ask(playerId: number, gift: BloodGift) {
    skyrimtogether.bloodlineAsk(playerId, gift);
  }

  private onSelf(bloodline: Bloodline) {
    this.log('onBloodlineSelf', arguments);
    this.zone.run(() => this.self.next(bloodline));
  }

  private onState(playerId: number, bloodline: Bloodline) {
    this.log('onBloodlineState', arguments);
    this.zone.run(() => {
      this.players.next({ ...this.players.getValue(), [playerId]: bloodline });
    });
  }

  private onAsked(playerId: number, gift: BloodGift) {
    this.log('onBloodlineAsked', arguments);
    this.zone.run(() => {
      this.popupNotificationService.addMessage({
        messageKey: ASKED_MESSAGES[gift] ?? ASKED_MESSAGES[BloodGift.VampireBite],
        messageParams: { from: this.nameOf(playerId) },
        icon: gift === BloodGift.WerewolfBlood ? faDroplet : faTooth,
        duration: 60000,
        actions: [
          {
            nameKey: 'COMPONENT.NOTIFICATIONS.ACCEPT',
            callback: () => skyrimtogether.bloodlineAccept(playerId),
          },
          {
            nameKey: 'COMPONENT.NOTIFICATIONS.DECLINE',
            callback: () => skyrimtogether.bloodlineDecline(playerId),
          },
        ],
      });
    });
  }

  private onClosed(
    reason: BloodlineCloseReason,
    playerId: number,
    gift: BloodGift,
  ) {
    // The game already says what happened on the HUD.
    this.log('onBloodlineClosed', arguments);
  }

  private nameOf(playerId: number): string {
    return this.playerListService.getPlayerById(playerId)?.name ?? '???';
  }

  private log(name: string, args: IArguments) {
    if (environment.game) {
      console.log(
        `%c${name}`,
        'background: #8b0000; color: #fff; padding: 3px; font-size: 9px;',
        ...Array.from(args).map(v => JSON.stringify(v)),
      );
    }
  }
}
