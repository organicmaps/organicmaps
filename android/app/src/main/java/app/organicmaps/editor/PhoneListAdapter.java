package app.organicmaps.editor;

import android.text.TextUtils;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.util.UiUtils;
import com.google.android.material.textfield.TextInputEditText;
import com.google.android.material.textfield.TextInputLayout;
import java.util.ArrayList;
import java.util.List;

public class PhoneListAdapter extends RecyclerView.Adapter<PhoneListAdapter.ViewHolder>
{
  private final String mRawPhones;
  private final List<String> mSourcePhones = new ArrayList<>();
  private final List<String> mPhones;

  PhoneListAdapter(@NonNull String source, @Nullable List<String> draft)
  {
    mRawPhones = source;
    for (String phone : source.split(";"))
    {
      phone = phone.trim();
      if (!phone.isEmpty())
        mSourcePhones.add(phone);
    }

    mPhones = new ArrayList<>(draft == null ? mSourcePhones : draft);
    if (draft == null)
      mPhones.add("");
  }

  // Include incomplete and empty rows. The last row is the input for adding a number.
  @NonNull
  ArrayList<String> getDraft()
  {
    return new ArrayList<>(mPhones);
  }

  private List<String> nonBlankRows()
  {
    final List<String> rows = new ArrayList<>();
    for (String phone : mPhones)
    {
      phone = phone.trim();
      if (!phone.isEmpty())
        rows.add(phone);
    }
    return rows;
  }

  boolean hasEdits()
  {
    return !nonBlankRows().equals(mSourcePhones);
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
    holder.setPhone(mPhones.get(position));
    holder.setNewPhoneRow(position == mPhones.size() - 1);
  }

  @Override
  public int getItemCount()
  {
    return mPhones.size();
  }

  public String getPhoneList()
  {
    final List<String> rows = nonBlankRows();
    return rows.equals(mSourcePhones) ? mRawPhones : TextUtils.join(";", rows);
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
      final TextInputLayout phoneInput = itemView.findViewById(R.id.phone_input);
      mInput.addTextChangedListener(new StringUtils.SimpleTextWatcher() {
        @Override
        public void onTextChanged(CharSequence s, int start, int before, int count)
        {
          UiUtils.setInputError(phoneInput,
                                Editor.nativeIsPhoneValid(s.toString()) ? 0 : R.string.error_enter_correct_phone);
          updatePhoneItem(getBindingAdapterPosition(), s.toString());
          if (isNewPhoneRow)
            setNewPhoneRow(false); // When user edits text in new phone row then it's not a new phone row anymore
        }
      });

      deleteButton = itemView.findViewById(R.id.delete_icon);
      deleteButton.setOnClickListener(this);

      setNewPhoneRow(isNewPhoneRow);
    }

    public void setPhone(String phone)
    {
      if (!mInput.getText().toString().equals(phone))
        mInput.setText(phone);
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
    if (position == RecyclerView.NO_POSITION)
      return;

    mPhones.set(position, text);
    if (position == mPhones.size() - 1 && !text.isEmpty())
    {
      mPhones.add("");
      notifyItemInserted(mPhones.size() - 1);
    }
  }

  void deleteItem(int position)
  {
    mPhones.remove(position);
    notifyItemRemoved(position);
  }

  public int findInvalidPhone()
  {
    if (!hasEdits())
      return -1; // Do not validate phones if there were no edits

    for (int i = 0; i < mPhones.size(); i++)
    {
      String number = mPhones.get(i);
      if (!Editor.nativeIsPhoneValid(number))
        return i;
    }

    return -1;
  }
}
