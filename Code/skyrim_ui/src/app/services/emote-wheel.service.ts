import { Injectable, NgZone, OnDestroy } from '@angular/core';
import { BehaviorSubject, Subject } from 'rxjs';

const EVENTS = [
  'emoteWheelOpen',
  'emoteWheelClose',
  'emoteWheelRelease',
] as const;

export interface Emote {
  /** The animation event the game plays; also the emote's id. */
  event: string;
  label: string;
  category: number;
  /** Holds a pose until stopped. */
  looping: boolean;
}

export interface EmoteWheel {
  categories: string[];
  emotes: Emote[];
  /** The pose the player holds now ('' if none): the center of the wheel stops it. */
  pose: string;
}

/**
 * The emote wheel: the game opens it while G is held (or after a tap), with the list of emotes; we answer with the
 * emote picked (emotePlay), Stop (emoteStop) or nothing (emoteWheelClose). Letting go of G asks us to pick whatever is
 * under the cursor (emoteWheelRelease).
 */
@Injectable({
  providedIn: 'root',
})
export class EmoteWheelService implements OnDestroy {
  readonly wheel$ = new BehaviorSubject<EmoteWheel | null>(null);
  /** Letting go of G: the wheel picks what is under the cursor. */
  readonly release$ = new Subject<void>();

  constructor(private readonly zone: NgZone) {
    skyrimtogether.on(
      'emoteWheelOpen',
      (categories: string[], emotes: [string, string, number, boolean][], pose: string) =>
        this.zone.run(() =>
          this.wheel$.next({
            categories: categories ?? [],
            emotes: (emotes ?? []).map(([event, label, category, looping]) => ({
              event,
              label,
              category,
              looping,
            })),
            pose: pose ?? '',
          }),
        ),
    );
    skyrimtogether.on('emoteWheelClose', () =>
      this.zone.run(() => this.wheel$.next(null)),
    );
    skyrimtogether.on('emoteWheelRelease', () =>
      this.zone.run(() => this.release$.next()),
    );
  }

  ngOnDestroy(): void {
    for (const event of EVENTS) {
      skyrimtogether.off(event);
    }
  }

  get isOpen(): boolean {
    return this.wheel$.getValue() !== null;
  }

  play(emote: Emote) {
    this.wheel$.next(null);
    skyrimtogether.emotePlay(emote.event);
  }

  stop() {
    this.wheel$.next(null);
    skyrimtogether.emoteStop();
  }

  close() {
    this.wheel$.next(null);
    skyrimtogether.emoteWheelClose();
  }
}
