import {
  Component,
  EventEmitter,
  Input,
  OnDestroy,
  OnInit,
  Output,
  ChangeDetectionStrategy,
} from '@angular/core';
import {
  PopupNotifactionAction,
  PopupNotification,
} from '../../models/popup-notification';
import { DestroyService } from '../../services/destroy.service';

@Component({
  selector: 'app-notification-popup',
  templateUrl: './notification-popup.component.html',
  styleUrls: ['./notification-popup.component.scss'],
  providers: [DestroyService],
  changeDetection: ChangeDetectionStrategy.Eager,
  standalone: false,
})
export class NotificationPopupComponent implements OnInit, OnDestroy {
  duration: number;
  eraseTimer: number | null = null;
  eraseTimingStart?: number;
  eraseTTL: number;

  @Input() notification: PopupNotification;
  @Output() remove = new EventEmitter<boolean>();

  ngOnInit() {
    this.duration = this.notification.duration ?? 5000;
    this.eraseTTL = this.duration;
    if (this.eraseTTL !== 0) {
      this.startTimer();
    }
  }

  ngOnDestroy() {
    this.stopTimer();
  }

  onEnter() {
    if (this.eraseTTL !== 0 && !this.notification.keepOnClick) {
      this.eraseTTL -= Date.now() - this.eraseTimingStart!;
      this.stopTimer();
    }
  }

  onLeave() {
    if (this.eraseTTL !== 0 && !this.notification.keepOnClick) {
      this.startTimer();
    }
  }

  startTimer() {
    this.stopTimer();
    this.eraseTimer = setTimeout(() => this.remove.emit(false), this.eraseTTL);
    this.eraseTimingStart = Date.now();
  }

  private stopTimer(): void {
    if (this.eraseTimer !== null) {
      clearTimeout(this.eraseTimer);
      this.eraseTimer = null;
    }
  }

  async clickNotification() {
    if (!this.notification.keepOnClick) {
      this.remove.emit(true);
    }
  }

  clickAction(action: PopupNotifactionAction, event: MouseEvent) {
    action.callback();
    if (this.notification.keepOnClick) {
      // The sender removes the popup once the answer took effect (a refused answer leaves the question open).
      event.stopPropagation();
    }
  }
}
