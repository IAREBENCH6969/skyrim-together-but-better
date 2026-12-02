import { IconDefinition } from '@fortawesome/fontawesome-svg-core';

export interface PopupNotification {
  /** Translation Key. Plaintext should **NOT** be used */
  messageKey: string;
  messageParams?: Record<string, any>;
  imageUrl?: string;
  icon?: IconDefinition;
  /** milliseconds */
  duration?: number;
  actions?: PopupNotifactionAction[];
  /** Lets the sender remove it again (see PopupNotificationService.removeMessage). */
  id?: string;
  /**
   * Answered only through its buttons: a click elsewhere on it, or on a button, doesn't remove it, and hovering
   * doesn't hold its timer. The sender removes it when the question is settled.
   */
  keepOnClick?: boolean;
}

export interface PopupNotifactionAction {
  /** Translation Key. Plaintext should **NOT** be used */
  nameKey: string;
  callback: () => void;
}
