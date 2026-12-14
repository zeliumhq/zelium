// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview ZeliumUnderHeadingMixin sets 'under-heading' on a
 * settings-section while its title repeats the heading settings-main shows
 * over the current page, so the styles can drop the title and the space it
 * stands in. It goes over RouteObserverMixinLit, which tells it the route.
 */

import type {CrLitElement, PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import type {Route, RouteObserverMixinInterface} from '../router.js';
import {getZeliumHeading} from '../zelium_tabs.js';

type Constructor<T> = new (...args: any[]) => T;

export const ZeliumUnderHeadingMixin =
    <T extends Constructor<CrLitElement>>(superClass: T): T&
    Constructor<RouteObserverMixinInterface> => {
      class ZeliumUnderHeadingMixin extends superClass implements
          RouteObserverMixinInterface {
        /** The heading settings-main shows over the current page. */
        private heading_: string = '';

        override willUpdate(changedProperties: PropertyValues<this>) {
          super.willUpdate(changedProperties);
          const title = (this as unknown as {pageTitle: string}).pageTitle;
          this.toggleAttribute(
              'under-heading', !!title && title === this.heading_);
        }

        currentRouteChanged(route: Route) {
          const heading = getZeliumHeading(route);
          if (heading !== this.heading_) {
            this.heading_ = heading;
            this.requestUpdate();
          }
        }
      }
      return ZeliumUnderHeadingMixin;
    };
