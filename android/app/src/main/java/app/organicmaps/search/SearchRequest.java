package app.organicmaps.search;

import androidx.annotation.Nullable;

/** A search with its input language and category matching mode. */
public final class SearchRequest
{
  /** Initial query; may be null/empty to just open an empty search (e.g. route-point picking). */
  @Nullable
  public final String query;
  /** Input locale for the query, or null to use the keyboard locale. */
  @Nullable
  public final String locale;
  /** Category shortcuts and pure suggestions request type-only matching. */
  public final boolean isCategory;

  public SearchRequest(@Nullable String query, @Nullable String locale)
  {
    this(query, locale, false);
  }

  public SearchRequest(@Nullable String query, @Nullable String locale, boolean isCategory)
  {
    this.query = query;
    this.locale = locale;
    this.isCategory = isCategory;
  }
}
