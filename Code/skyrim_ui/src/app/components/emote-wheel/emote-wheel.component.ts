import {
  ChangeDetectionStrategy,
  ChangeDetectorRef,
  Component,
  HostListener,
  OnDestroy,
} from '@angular/core';
import { Subscription } from 'rxjs';
import {
  Emote,
  EmoteWheel,
  EmoteWheelService,
} from '../../services/emote-wheel.service';

/** Size of the wheel, in SVG units (the SVG scales with the screen). */
const SIZE = 600;
const CENTER = SIZE / 2;
const OUTER = 290;
const INNER = 110;
/** Where the labels sit, between the two rings. */
const LABEL_RADIUS = (OUTER + INNER) / 2 + 8;
const LAST_PAGE_KEY = 'emoteWheelPage';

interface Slice {
  emote: Emote;
  path: string;
  labelX: number;
  labelY: number;
  /** Label words, split for long names. */
  lines: string[];
}

/**
 * The emote wheel. Pages hold the emotes of one category each; the mouse wheel, the arrow keys or the tabs above
 * switch pages. The cursor's direction from the center picks the slice, so it works from anywhere on the screen,
 * the way game wheels do.
 */
@Component({
  selector: 'app-emote-wheel',
  templateUrl: './emote-wheel.component.html',
  styleUrls: ['./emote-wheel.component.scss'],
  changeDetection: ChangeDetectionStrategy.OnPush,
  standalone: false,
})
export class EmoteWheelComponent implements OnDestroy {
  readonly size = SIZE;
  readonly center = CENTER;
  readonly inner = INNER;
  readonly outer = OUTER;

  wheel: EmoteWheel | null = null;
  page = Number(localStorage.getItem(LAST_PAGE_KEY) ?? 0) || 0;
  slices: Slice[] = [];
  /** Index of the slice under the cursor, -1 for the center, null for nothing. */
  hovered: number | null = null;

  private readonly subscriptions: Subscription[] = [];

  constructor(
    private readonly emoteWheelService: EmoteWheelService,
    private readonly changeDetector: ChangeDetectorRef,
  ) {
    this.subscriptions.push(
      this.emoteWheelService.wheel$.subscribe(wheel => {
        this.wheel = wheel;
        this.hovered = null;
        if (wheel) {
          this.setPage(this.page);
        }
        this.changeDetector.markForCheck();
      }),
      this.emoteWheelService.release$.subscribe(() => this.pick()),
    );
  }

  ngOnDestroy(): void {
    this.subscriptions.forEach(s => s.unsubscribe());
  }

  get hoveredEmote(): Emote | null {
    return this.hovered !== null && this.hovered >= 0
      ? (this.slices[this.hovered]?.emote ?? null)
      : null;
  }

  get pose(): Emote | null {
    return this.wheel?.emotes.find(e => e.event === this.wheel?.pose) ?? null;
  }

  setPage(page: number) {
    const count = this.wheel?.categories.length ?? 0;
    if (!count) {
      return;
    }
    this.page = ((page % count) + count) % count;
    localStorage.setItem(LAST_PAGE_KEY, String(this.page));
    this.buildSlices();
    this.hovered = null;
    this.changeDetector.markForCheck();
  }

  @HostListener('document:wheel', ['$event'])
  onWheel(event: WheelEvent) {
    if (!this.wheel) {
      return;
    }
    this.setPage(this.page + (event.deltaY > 0 ? 1 : -1));
  }

  @HostListener('document:keydown', ['$event'])
  onKeyDown(event: KeyboardEvent) {
    if (!this.wheel) {
      return;
    }
    if (event.key === 'ArrowRight' || event.key === 'ArrowDown') {
      this.setPage(this.page + 1);
    } else if (event.key === 'ArrowLeft' || event.key === 'ArrowUp') {
      this.setPage(this.page - 1);
    } else if (event.key === 'Enter') {
      this.pick();
    } else if (event.key >= '1' && event.key <= '9') {
      this.setPage(Number(event.key) - 1);
    }
  }

  @HostListener('document:mousemove', ['$event'])
  onMouseMove(event: MouseEvent) {
    if (!this.wheel) {
      return;
    }
    const hovered = this.sliceAt(event.clientX, event.clientY);
    if (hovered !== this.hovered) {
      this.hovered = hovered;
      this.changeDetector.markForCheck();
    }
  }

  onWheelClick(event: MouseEvent) {
    event.stopPropagation();
    this.hovered = this.sliceAt(event.clientX, event.clientY);
    this.pick();
  }

  /** Plays what is under the cursor, stops the pose (center), or just closes. */
  pick() {
    if (!this.wheel) {
      return;
    }
    const emote = this.hoveredEmote;
    if (emote) {
      this.emoteWheelService.play(emote);
    } else if (this.hovered === -1 && this.pose) {
      this.emoteWheelService.stop();
    } else {
      this.emoteWheelService.close();
    }
  }

  trackSlice(_: number, slice: Slice) {
    return slice.emote.event;
  }

  /** Which slice a point of the screen is in, by its direction from the wheel's center. */
  private sliceAt(x: number, y: number): number | null {
    const svg = document.querySelector('.emote-wheel svg');
    if (!svg || !this.slices.length) {
      return null;
    }
    const box = svg.getBoundingClientRect();
    const scale = box.width / SIZE;
    const dx = x - (box.left + box.width / 2);
    const dy = y - (box.top + box.height / 2);
    const distance = Math.hypot(dx, dy) / scale;
    if (distance < INNER) {
      return -1;
    }
    // A small dead zone just outside the center, so the cursor resting near it picks nothing by accident.
    if (distance < INNER + 4) {
      return null;
    }
    // 0 at the top, clockwise.
    const angle = (Math.atan2(dx, -dy) + 2 * Math.PI) % (2 * Math.PI);
    const step = (2 * Math.PI) / this.slices.length;
    return Math.floor(((angle + step / 2) % (2 * Math.PI)) / step);
  }

  private buildSlices() {
    const emotes = (this.wheel?.emotes ?? []).filter(
      e => e.category === this.page,
    );
    const count = emotes.length;
    const step = (2 * Math.PI) / Math.max(count, 1);
    this.slices = emotes.map((emote, i) => {
      const start = i * step - step / 2;
      const end = start + step;
      const mid = i * step;
      return {
        emote,
        path: this.slicePath(start, end),
        labelX: CENTER + LABEL_RADIUS * Math.sin(mid),
        labelY: CENTER - LABEL_RADIUS * Math.cos(mid),
        lines: this.splitLabel(emote.label),
      };
    });
  }

  private slicePath(start: number, end: number): string {
    const gap = 0.012;
    const a0 = start + gap;
    const a1 = end - gap;
    const point = (r: number, a: number) =>
      `${(CENTER + r * Math.sin(a)).toFixed(2)} ${(CENTER - r * Math.cos(a)).toFixed(2)}`;
    const large = a1 - a0 > Math.PI ? 1 : 0;
    return [
      `M ${point(INNER + 6, a0)}`,
      `L ${point(OUTER, a0)}`,
      `A ${OUTER} ${OUTER} 0 ${large} 1 ${point(OUTER, a1)}`,
      `L ${point(INNER + 6, a1)}`,
      `A ${INNER + 6} ${INNER + 6} 0 ${large} 0 ${point(INNER + 6, a0)}`,
      'Z',
    ].join(' ');
  }

  private splitLabel(label: string): string[] {
    if (label.length <= 11 || !label.includes(' ')) {
      return [label];
    }
    const words = label.split(' ');
    let best = [label];
    let bestScore = Infinity;
    for (let i = 1; i < words.length; i++) {
      const a = words.slice(0, i).join(' ');
      const b = words.slice(i).join(' ');
      const score = Math.max(a.length, b.length);
      if (score < bestScore) {
        bestScore = score;
        best = [a, b];
      }
    }
    return best;
  }
}
