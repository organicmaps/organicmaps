public extension NSAttributedString {
  @objc
  class func string(withHtml htmlString: String, defaultAttributes attributes: [NSAttributedString.Key: Any]) -> NSAttributedString? {
    guard let data = htmlString.data(using: .utf8), let text = try? NSMutableAttributedString(data: data,
                                                                                              options: [.documentType: NSAttributedString.DocumentType.html,
                                                                                                        .characterEncoding: String.Encoding.utf8.rawValue],
                                                                                              documentAttributes: nil) else { return nil }
    text.addAttributes(attributes, range: NSMakeRange(0, text.length))
    return text
  }
}

extension NSMutableAttributedString {
  convenience init?(htmlString: String, baseFont: UIFont, paragraphStyle: NSParagraphStyle) {
    guard let data = htmlString.data(using: .utf8) else { return nil }

    do {
      try self.init(data: data,
                    options: [.documentType: NSAttributedString.DocumentType.html,
                              .characterEncoding: String.Encoding.utf8.rawValue],
                    documentAttributes: nil)
    } catch {
      return nil
    }

    enumerateFont(baseFont)
    enumerateAttribute(.paragraphStyle, in: NSMakeRange(0, length), options: []) { value, range, _ in
      if let existingStyle = (value as? NSParagraphStyle)?.mutableCopy() as? NSMutableParagraphStyle {
        existingStyle.lineSpacing = paragraphStyle.lineSpacing
        addAttribute(.paragraphStyle, value: existingStyle, range: range)
      } else {
        addAttribute(.paragraphStyle, value: paragraphStyle, range: range)
      }
    }
  }

  private func enumerateFont(_ baseFont: UIFont) {
    enumerateAttribute(.font, in: NSMakeRange(0, length), options: []) { value, range, _ in
      if let font = value as? UIFont,
         let descriptor = baseFont.fontDescriptor.withSymbolicTraits(font.fontDescriptor.symbolicTraits) {
        let newFont = UIFont(descriptor: descriptor, size: baseFont.pointSize)
        addAttribute(.font, value: newFont, range: range)
      } else {
        addAttribute(.font, value: baseFont, range: range)
      }
    }
  }

  func enumerateAttachments(estimatedWidth: CGFloat) {
    enumerateAttribute(.attachment, in: NSMakeRange(0, length), options: []) { value, range, _ in
      if let attachement = value as? NSTextAttachment,
         let image = attachement.image(forBounds: attachement.bounds, textContainer: NSTextContainer(), characterIndex: range.location), image.size.width > estimatedWidth || attachement.bounds.width > estimatedWidth {
        let resizedAttachment = NSTextAttachment()
        if image.size.width > estimatedWidth {
          let newImage = resizeImage(image: image, scale: estimatedWidth / image.size.width) ?? image
          resizedAttachment.image = newImage
        } else {
          resizedAttachment.image = image
        }
        addAttribute(.attachment, value: resizedAttachment, range: range)
      }
    }
  }

  private func resizeImage(image: UIImage, scale: CGFloat) -> UIImage? {
    let newSize = CGSize(width: image.size.width * scale, height: image.size.height * scale)
    let rect = CGRect(origin: CGPoint.zero, size: newSize)

    let renderer = UIGraphicsImageRenderer(size: newSize)
    return renderer.image { _ in
      image.draw(in: rect)
    }
  }
}
