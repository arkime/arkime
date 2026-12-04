/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/

// Undo and redo for a dashboard's edits: each saved layout is a snapshot, the
// ones before it can be undone back to and the ones undone redone. The history
// lives as long as the page; loading another dashboard starts it over.

export const HISTORY_LIMIT = 100;

// Snapshots are strings (the saved layout as JSON), so a save that changed
// nothing is the same snapshot and isn't a step.
export class DashboardHistory {
  constructor (limit = HISTORY_LIMIT) {
    this.limit = limit;
    this.reset(null);
  }

  /** Starts over from this snapshot (a dashboard was loaded). */
  reset (snapshot) {
    this.past = [];
    this.future = [];
    this.current = snapshot;
    this.base = snapshot; // what revert goes back to
  }

  /**
   * A saved layout: an edit that can be undone, unless it's what is already
   * current (a save that changed nothing). The first one, with nothing
   * before it, is only where undo stops.
   * @returns {boolean} whether it is a new step
   */
  record (snapshot) {
    if (this.current === null) { this.current = snapshot; this.base = snapshot; return false; }
    if (snapshot === this.current) { return false; }
    this.past.push(this.current);
    if (this.past.length > this.limit) { this.past.shift(); }
    this.current = snapshot;
    this.future = [];
    return true;
  }

  get canUndo () { return this.past.length > 0; }
  get canRedo () { return this.future.length > 0; }
  get canRevert () { return this.base !== null && this.current !== this.base; }

  /**
   * Back to the dashboard as it was loaded, as one more step (so an undo
   * brings the edits back), even when more steps were made than are kept.
   * @returns {string|null} the snapshot to show, null when nothing changed
   */
  revert () {
    if (!this.canRevert) { return null; }
    this.record(this.base);
    return this.current;
  }

  /** @returns {string|null} the snapshot to show, null when there's none */
  undo () {
    if (!this.canUndo) { return null; }
    this.future.push(this.current);
    this.current = this.past.pop();
    return this.current;
  }

  /** @returns {string|null} the snapshot to show, null when there's none */
  redo () {
    if (!this.canRedo) { return null; }
    this.past.push(this.current);
    this.current = this.future.pop();
    return this.current;
  }
}
