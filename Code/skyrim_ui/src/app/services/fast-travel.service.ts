import { Injectable, NgZone, OnDestroy } from '@angular/core';
import { faPersonWalkingArrowRight } from '@fortawesome/free-solid-svg-icons';
import { environment } from '../../environments/environment';
import { PopupNotificationService } from './popup-notification.service';

const EVENTS = ['fastTravelInvite', 'fastTravelClosed'] as const;

const popupId = (playerId: number) => `fast-travel-${playerId}`;

/**
 * Group fast travel: when a party member fast travels from the map, offers to join them there. Joining is the game's
 * "teleport to player"; the game refuses it in combat or on a horse and says so on the HUD. The popup stays until the
 * game says the offer is over, so the two never disagree.
 */
@Injectable({
  providedIn: 'root',
})
export class FastTravelService implements OnDestroy {
  constructor(
    private readonly zone: NgZone,
    private readonly popupNotificationService: PopupNotificationService,
  ) {
    skyrimtogether.on('fastTravelInvite', this.onInvite.bind(this));
    skyrimtogether.on('fastTravelClosed', this.onClosed.bind(this));
  }

  ngOnDestroy(): void {
    for (const event of EVENTS) {
      skyrimtogether.off(event);
    }
  }

  private onInvite(playerId: number, name: string, destination: string) {
    this.log('onFastTravelInvite', arguments);
    this.zone.run(() => {
      this.popupNotificationService.removeMessage(popupId(playerId));
      this.popupNotificationService.addMessage({
        id: popupId(playerId),
        keepOnClick: true,
        messageKey: 'SERVICE.FAST_TRAVEL.INVITE',
        messageParams: { from: name, place: destination },
        icon: faPersonWalkingArrowRight,
        duration: 60000,
        actions: [
          {
            nameKey: 'SERVICE.FAST_TRAVEL.JOIN',
            callback: () => skyrimtogether.fastTravelJoin(playerId),
          },
          {
            nameKey: 'COMPONENT.NOTIFICATIONS.DECLINE',
            callback: () => skyrimtogether.fastTravelDecline(playerId),
          },
        ],
      });
    });
  }

  private onClosed(playerId: number, reason: string) {
    // However the offer ended (a button, Y or N in game, the time running out), the popup goes with it. The game
    // says what happened on the HUD.
    this.log('onFastTravelClosed', arguments);
    this.zone.run(() =>
      this.popupNotificationService.removeMessage(popupId(playerId)),
    );
  }

  private log(name: string, args: IArguments) {
    if (environment.game) {
      console.log(
        `%c${name}`,
        'background: #1e4d8b; color: #fff; padding: 3px; font-size: 9px;',
        ...Array.from(args).map(v => JSON.stringify(v)),
      );
    }
  }
}
