package app.organicmaps.editor;

import android.text.TextUtils;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.util.MultiTouchDelegate;
import app.organicmaps.util.UiUtils;
import app.organicmaps.widget.ButtonAccessibility;
import com.google.android.material.textfield.TextInputEditText;
import com.google.android.material.textfield.TextInputLayout;
import java.util.ArrayList;
import java.util.List;

public class PhoneListAdapter extends RecyclerView.Adapter<PhoneListAdapter.ViewHolder>
{
  private List<String> phonesData = new ArrayList<>();
  private List<String> sourcePhonesData = null;
  private final String rawPhonesData; // Source phone list

  public PhoneListAdapter(String phoneList)
  {
    rawPhonesData = phoneList;

    if (TextUtils.isEmpty(phoneList))
    {
      phonesData.add("");
      return;
    }

    phonesData = new ArrayList<>();
    for (String p : phoneList.split(";"))
    {
      p = p.trim();
      if (TextUtils.isEmpty(p))
        continue;
      phonesData.add(p);
    }

    sourcePhonesData = new ArrayList<>(phonesData); // Store copy of all phones to check for edits
    phonesData.add("");
  }

  // Extract non-empty phones rows.
  private List<String> nonBlankRows()
  {
    List<String> rows = new ArrayList<>();
    for (String p : phonesData)
    {
      p = p.trim();
      if (TextUtils.isEmpty(p))
        continue;
      rows.add(p);
    }

    return rows;
  }

  // Compare `phonesData` list and `sourecPhoneData` to find any differences.
  // Ignore empty elements of `phonesData`.
  public boolean hasEdits()
  {
    return !nonBlankRows().equals(sourcePhonesData);
  }

  @NonNull
  @Override
  public ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType)
  {
    return new ViewHolder(LayoutInflater.from(parent.getContext()).inflate(R.layout.item_phone, parent, false));
  }

  @Override
  public void onBindViewHolder(@NonNull PhoneListAdapter.ViewHolder holder, int position)
  {
    holder.setPhone(phonesData.get(position));
    holder.setNewPhoneRow(position == phonesData.size() - 1);
  }

  @Override
  public int getItemCount()
  {
    return phonesData.size();
  }

  @Override
  public long getItemId(int position)
  {
    return position;
  }

  public String getPhoneList()
  {
    if (!hasEdits())
      return rawPhonesData; // Return unchanged phones value

    StringBuilder sb = new StringBuilder();
    for (String p : phonesData)
    {
      p = p.trim();
      if (!TextUtils.isEmpty(p))
      {
        if (sb.length() > 0)
          sb.append(';');
        sb.append(p);
      }
    }
    return sb.toString();
  }

  protected class ViewHolder extends RecyclerView.ViewHolder implements View.OnClickListener
  {
    private boolean isNewPhoneRow = false;
    private final TextInputEditText mInput;
    private final ImageView deleteButton;

    public ViewHolder(@NonNull View itemView)
    {
      super(itemView);

      mInput = itemView.findViewById(R.id.input);
      deleteButton = itemView.findViewById(R.id.delete_icon);
      final TextInputLayout phoneInput = itemView.findViewById(R.id.phone_input);
      mInput.addTextChangedListener(new StringUtils.SimpleTextWatcher() {
        @Override
        public void onTextChanged(CharSequence s, int start, int before, int count)
        {
          UiUtils.setInputError(phoneInput,
                                Editor.nativeIsPhoneValid(s.toString()) ? 0 : R.string.error_enter_correct_phone);
          PhoneListAdapter.this.updatePhoneItem(ViewHolder.this.getBindingAdapterPosition(),
                                                mInput.getText().toString());
          if (isNewPhoneRow)
            setNewPhoneRow(false); // When user edits text in new phone row then it's not a new phone row anymore
          updateDeleteDescription();
        }
      });

      deleteButton.setOnClickListener(this);
      ButtonAccessibility.attach(deleteButton);
      var resources = itemView.getResources();
      MultiTouchDelegate.expand((ViewGroup) itemView, deleteButton,
                                resources.getDimensionPixelSize(R.dimen.margin_half_plus),
                                resources.getDimensionPixelSize(R.dimen.margin_base),
                                resources.getDimensionPixelSize(R.dimen.margin_half_plus),
                                resources.getDimensionPixelSize(R.dimen.margin_half));

      setNewPhoneRow(isNewPhoneRow);
    }

    public void setPhone(String phone)
    {
      if (!mInput.getText().toString().equals(phone))
        mInput.setText(phone);
      updateDeleteDescription();
    }

    private void updateDeleteDescription()
    {
      String phone = mInput.getText().toString().trim();
      deleteButton.setContentDescription(
          phone.isEmpty() ? itemView.getContext().getString(R.string.editor_delete_empty_phone)
                          : itemView.getContext().getString(R.string.editor_delete_phone_named, phone));
    }

    public void setNewPhoneRow(boolean newPhoneRow)
    {
      this.isNewPhoneRow = newPhoneRow;

      UiUtils.visibleIf(!newPhoneRow, deleteButton);

      if (newPhoneRow)
        mInput.setHint(R.string.phone_number);
      else
        mInput.setHint(null);
    }

    @Override
    public void onClick(View view)
    {
      if (view.getId() == R.id.delete_icon)
      {
        final int position = getBindingAdapterPosition();
        if (position != RecyclerView.NO_POSITION)
          PhoneListAdapter.this.deleteItem(position);
      }
    }
  }

  private void updatePhoneItem(int position, String text)
  {
    if (position == -1)
      return;

    phonesData.set(position, text);
    if (position == phonesData.size() - 1 && !text.isEmpty())
    {
      phonesData.add("");
      notifyItemInserted(phonesData.size() - 1);
    }
  }

  void deleteItem(int position)
  {
    phonesData.remove(position);
    notifyItemRemoved(position);
  }

  public int findInvalidPhone()
  {
    if (!hasEdits())
      return -1; // Do not validate phones if there were no edits

    for (int i = 0; i < phonesData.size(); i++)
    {
      String number = phonesData.get(i);
      if (!Editor.nativeIsPhoneValid(number))
        return i;
    }

    return -1;
  }
}
